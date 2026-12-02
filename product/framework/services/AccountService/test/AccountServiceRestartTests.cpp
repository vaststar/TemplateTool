#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <ucf/CoreFramework/CoreFrameworkCreator.h>
#include <ucf/CoreFramework/ICoreFramework.h>
#include <ucf/services/AccountService/AccountServiceCreator.h>
#include <ucf/services/AccountService/IAccountService.h>
#include <ucf/services/ClientInfoService/ClientInfoServiceCreator.h>
#include <ucf/services/ClientInfoService/IClientInfoService.h>
#include <ucf/services/DataWarehouseSchema/DataWarehouseSchemas.h>
#include <ucf/services/DataWarehouseService/DatabaseDataRecord.h>
#include <ucf/services/DataWarehouseService/DatabaseDataValue.h>
#include <ucf/services/DataWarehouseService/DataWarehouseServiceCreator.h>
#include <ucf/services/DataWarehouseService/IDataWarehouseService.h>
#include <ucf/utilities/FilePathUtils/FilePathUtils.h>

#include "AccountTestStorage.h"

namespace {

using namespace ucf::service;
using db::schema::LocalProfileTable;
using db::schema::RememberedAccountTable;
using db::schema::UserContactTable;
using ucf::service::test::ScopedStorageRoot;
using ucf::service::test::TemporaryDirectory;

struct SessionObserver final : IAccountServiceCallback
{
    explicit SessionObserver(IDataWarehouseService& warehouse) : warehouse(warehouse) {}

    void onUserSessionReady(const UserSession& session) override
    {
        CHECK(warehouse.isDatabaseReady(session.dbId));
        sessions.push_back(session);
    }

    void onUserSessionEnded(const UserSession& session) override
    {
        CHECK_FALSE(warehouse.isDatabaseReady(session.dbId));
        endedSessions.push_back(session);
    }

    IDataWarehouseService& warehouse;
    std::vector<UserSession> sessions;
    std::vector<UserSession> endedSessions;
};

struct LogoutDuringNotification final : IAccountServiceCallback
{
    explicit LogoutDuringNotification(IAccountService& account) : account(account) {}

    void onUserSessionReady(const UserSession&) override { duringReady = account.logout(); }
    void onUserSessionEnded(const UserSession&) override
    {
        CHECK_FALSE(account.currentSession());
        duringEnded = account.logout();
    }

    IAccountService& account;
    std::optional<LogoutResult> duringReady;
    std::optional<LogoutResult> duringEnded;
};

struct AccountRuntime
{
    const std::shared_ptr<ucf::framework::ICoreFramework> core = ucf::framework::createCoreFramework();
    const std::shared_ptr<IDataWarehouseService> warehouse = impl::createDataWarehouseService(core);
    const std::shared_ptr<IClientInfoService> clientInfo = impl::createClientInfoService(core);
    const std::shared_ptr<IAccountService> account = impl::createAccountService(core);
    const std::shared_ptr<SessionObserver> observer = std::make_shared<SessionObserver>(*warehouse);

    AccountRuntime()
    {
        core->initCoreFramework();
        core->registerService<IDataWarehouseService>(warehouse);
        core->registerService<IClientInfoService>(clientInfo);
        core->registerService<IAccountService>(account);
        account->registerCallback(observer);
        core->initServices();
    }

    ~AccountRuntime() { core->exitCoreFramework(); }
};

enum class RestartScenario { Remember, DoNotRemember, DifferentCandidate };

} // namespace

TEST_CASE("AccountService restores a remembered local profile after reopening SQLite", "[AccountService][Integration][Restart]")
{
    const auto scenario = GENERATE(RestartScenario::Remember, RestartScenario::DoNotRemember,
                                   RestartScenario::DifferentCandidate);
    const bool remember = scenario != RestartScenario::DoNotRemember;
    const bool changeCandidate = scenario == RestartScenario::DifferentCandidate;
    CAPTURE(remember, changeCandidate);

    const TemporaryDirectory directory;
    const ScopedStorageRoot storageRoot{directory.path};
    std::optional<UserSession> firstSession;
    std::string otherUserId;
    {
        const AccountRuntime first;
        CHECK_FALSE(first.account->createLocalProfile());
        REQUIRE(first.clientInfo->initializeSharedDatabase());
        const auto profile = first.account->createLocalProfile();
        const auto otherProfile = first.account->createLocalProfile();
        REQUIRE(profile);
        REQUIRE(otherProfile);
        REQUIRE(*profile != *otherProfile);
        otherUserId = *otherProfile;

        const auto appDataRoot = ucf::utilities::FilePathUtils::pathFromUtf8(first.clientInfo->getAppDataStoragePath());
        const auto userDbPath = appDataRoot / "users" / *profile / "user.db";
        CHECK_FALSE(std::filesystem::exists(userDbPath));
        CHECK(first.account->loginLocalProfile("00000000-0000-4000-8000-000000000000", true) == LocalLoginResult::Failed);
        REQUIRE(first.account->loginLocalProfile(*profile, remember) == LocalLoginResult::SignedIn);
        CHECK(first.account->loginLocalProfile(otherUserId, true) == LocalLoginResult::Failed);
        firstSession = first.account->currentSession();
        REQUIRE(firstSession);
        CHECK(firstSession->userId == *profile);
        CHECK(firstSession->dbId == "user:" + *profile);
        CHECK_FALSE(firstSession->sessionId.empty());
        CHECK(std::filesystem::is_regular_file(userDbPath));
        REQUIRE(first.observer->sessions.size() == 1);
        CHECK(first.observer->sessions.front().sessionId == firstSession->sessionId);
        CHECK_FALSE(first.warehouse->isDatabaseReady("user:" + otherUserId));

        REQUIRE(first.warehouse->insertIntoDatabase(firstSession->dbId, UserContactTable::TableName,
            {UserContactTable::ContactIdField, UserContactTable::ContactFullNameField}, {{"local", "Local contact"}}));
        if (changeCandidate)
        {
            REQUIRE(first.warehouse->updateInDatabase("shared", RememberedAccountTable::TableName,
                {RememberedAccountTable::UserIdField}, {otherUserId},
                {{RememberedAccountTable::SlotField, RememberedAccountTable::LastUsedSlot, model::DBOperatorType::Equal}}) == 1);
        }
    }

    const AccountRuntime restarted;
    CHECK_FALSE(restarted.account->currentSession());
    REQUIRE(restarted.clientInfo->initializeSharedDatabase());
    REQUIRE(restarted.clientInfo->initializeSharedDatabase());
    CHECK_FALSE(restarted.warehouse->isDatabaseReady("user:" + otherUserId));
    const auto restored = restarted.account->currentSession();
    if (scenario != RestartScenario::Remember)
    {
        CHECK_FALSE(restored);
        CHECK_FALSE(restarted.warehouse->isDatabaseReady(firstSession->dbId));
        CHECK(restarted.observer->sessions.empty());
        return;
    }

    REQUIRE(restored);
    CHECK(restored->userId == firstSession->userId);
    CHECK(restored->dbId == firstSession->dbId);
    CHECK_FALSE(restored->sessionId.empty());
    CHECK(restored->sessionId != firstSession->sessionId);
    REQUIRE(restarted.observer->sessions.size() == 1);
    CHECK(restarted.observer->sessions.front().sessionId == restored->sessionId);
    std::string contactName;
    restarted.warehouse->fetchFromDatabase(restored->dbId, UserContactTable::TableName,
        {UserContactTable::ContactFullNameField}, {}, [&](const model::DatabaseDataRecords& records) {
            if (records.size() == 1)
            {
                contactName = records.front().getColumnData(UserContactTable::ContactFullNameField).getStringValue();
            }
        });
    CHECK(contactName == "Local contact");
}

TEST_CASE("AccountService retries a busy logout and retains profile data across restart", "[AccountService][Integration][Restart]")
{
    const TemporaryDirectory directory;
    const ScopedStorageRoot storageRoot{directory.path};
    std::optional<UserSession> original;
    {
        const AccountRuntime first;
        REQUIRE(first.clientInfo->initializeSharedDatabase());
        const auto profile = first.account->createLocalProfile();
        REQUIRE(profile);
        const auto reentrantObserver = std::make_shared<LogoutDuringNotification>(*first.account);
        first.account->registerCallback(reentrantObserver);

        REQUIRE(first.account->loginLocalProfile(*profile, true) == LocalLoginResult::SignedIn);
        CHECK(reentrantObserver->duringReady == LogoutResult::Busy);
        original = first.account->currentSession();
        REQUIRE(original);
        REQUIRE(first.warehouse->count("shared", RememberedAccountTable::TableName, {}) == 1);
        REQUIRE(first.warehouse->insertIntoDatabase(original->dbId, UserContactTable::TableName,
            {UserContactTable::ContactIdField, UserContactTable::ContactFullNameField}, {{"local", "Local contact"}}));

        std::optional<LogoutResult> busyResult;
        first.warehouse->fetchFromDatabase(original->dbId, UserContactTable::TableName,
            {UserContactTable::ContactFullNameField}, {}, [&](const model::DatabaseDataRecords& records) {
                CHECK(records.size() == 1);
                busyResult = first.account->logout();
            });
        CHECK(busyResult == LogoutResult::Busy);
        const auto stillSignedIn = first.account->currentSession();
        REQUIRE(stillSignedIn);
        CHECK(stillSignedIn->sessionId == original->sessionId);
        CHECK(first.warehouse->isDatabaseReady(original->dbId));
        CHECK(first.observer->endedSessions.empty());
        CHECK(first.warehouse->count("shared", RememberedAccountTable::TableName, {}) == 0);
        CHECK(first.warehouse->count("shared", LocalProfileTable::TableName,
            {{LocalProfileTable::AutoLoginAllowedField, 1, model::DBOperatorType::Equal}}) == 0);

        REQUIRE(first.account->logout() == LogoutResult::SignedOut);
        CHECK(reentrantObserver->duringEnded == LogoutResult::Busy);
        CHECK_FALSE(first.account->currentSession());
        CHECK_FALSE(first.warehouse->isDatabaseReady(original->dbId));
        CHECK(first.warehouse->isDatabaseReady("shared"));
        CHECK(first.account->logout() == LogoutResult::NoSession);
        REQUIRE(first.observer->endedSessions.size() == 1);
        CHECK(first.observer->endedSessions.front().sessionId == original->sessionId);
    }

    const AccountRuntime restarted;
    REQUIRE(restarted.clientInfo->initializeSharedDatabase());
    CHECK_FALSE(restarted.account->currentSession());
    CHECK(restarted.observer->sessions.empty());
    CHECK_FALSE(restarted.warehouse->isDatabaseReady(original->dbId));

    REQUIRE(restarted.account->loginLocalProfile(original->userId, false) == LocalLoginResult::SignedIn);
    const auto reopened = restarted.account->currentSession();
    REQUIRE(reopened);
    CHECK(reopened->dbId == original->dbId);
    std::string contactName;
    restarted.warehouse->fetchFromDatabase(reopened->dbId, UserContactTable::TableName,
        {UserContactTable::ContactFullNameField}, {}, [&](const model::DatabaseDataRecords& records) {
            if (records.size() == 1)
            {
                contactName = records.front().getColumnData(UserContactTable::ContactFullNameField).getStringValue();
            }
        });
    CHECK(contactName == "Local contact");
}
