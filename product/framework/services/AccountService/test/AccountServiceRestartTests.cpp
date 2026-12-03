#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <ucf/CoreFramework/CoreFrameworkCreator.h>
#include <ucf/CoreFramework/ICoreFramework.h>
#include <ucf/services/AccountService/AccountServiceCreator.h>
#include <ucf/services/AccountService/IAccountService.h>
#include <ucf/services/ClientInfoService/ClientInfoServiceCreator.h>
#include <ucf/services/ClientInfoService/IClientInfoService.h>
#include <ucf/services/DataWarehouseSchema/DataWarehouseSchemas.h>
#include <ucf/services/DataWarehouseService/DatabaseConfig.h>
#include <ucf/services/DataWarehouseService/DatabaseDataRecord.h>
#include <ucf/services/DataWarehouseService/DatabaseDataValue.h>
#include <ucf/services/DataWarehouseService/DataWarehouseServiceCreator.h>
#include <ucf/services/DataWarehouseService/IDataWarehouseService.h>
#include <ucf/utilities/FilePathUtils/FilePathUtils.h>

#include "AccountTestAutoLogin.h"
#include "AccountTestStorage.h"

namespace {

using namespace ucf::service;
using db::schema::LocalProfileTable;
using db::schema::RememberedAccountTable;
using db::schema::UserContactTable;
using ucf::service::test::checkAutoLoginEvents;
using ucf::service::test::ScopedStorageRoot;
using ucf::service::test::TemporaryDirectory;

struct SessionObserver final : IAccountServiceCallback
{
    explicit SessionObserver(std::shared_ptr<IDataWarehouseService> warehouse)
        : mWarehouse(std::move(warehouse))
    {
    }

    void onUserSessionReady(const UserSession& session) override
    {
        const auto databaseOpen = mWarehouse->isDatabaseReady(session.dbId);
        std::scoped_lock lock(mMutex);
        mDatabaseStateCorrect = mDatabaseStateCorrect && databaseOpen;
        mSessions.push_back(session);
    }

    void onUserSessionEnded(const UserSession& session) override
    {
        const auto databaseClosed = !mWarehouse->isDatabaseReady(session.dbId);
        std::scoped_lock lock(mMutex);
        mDatabaseStateCorrect = mDatabaseStateCorrect && databaseClosed;
        mEndedSessions.push_back(session);
    }

    std::vector<UserSession> sessions() const
    {
        std::scoped_lock lock(mMutex);
        return mSessions;
    }

    std::vector<UserSession> endedSessions() const
    {
        std::scoped_lock lock(mMutex);
        return mEndedSessions;
    }

    bool databaseStateCorrect() const
    {
        std::scoped_lock lock(mMutex);
        return mDatabaseStateCorrect;
    }

private:
    const std::shared_ptr<IDataWarehouseService> mWarehouse;
    mutable std::mutex mMutex;
    std::vector<UserSession> mSessions;
    std::vector<UserSession> mEndedSessions;
    bool mDatabaseStateCorrect = true;
};

struct LogoutDuringNotification final : IAccountServiceCallback
{
    explicit LogoutDuringNotification(IAccountService& account) : account(account) {}

    void onUserSessionReady(const UserSession&) override { duringReady = account.logout(); }
    void onUserSessionEnded(const UserSession&) override
    {
        sessionClearedWhenEnded = !account.currentSession();
        duringEnded = account.logout();
    }

    IAccountService& account;
    std::optional<LogoutResult> duringReady;
    std::optional<LogoutResult> duringEnded;
    bool sessionClearedWhenEnded = false;
};

struct AccountRuntime
{
    const std::shared_ptr<ucf::framework::ICoreFramework> core = ucf::framework::createCoreFramework();
    const std::shared_ptr<IDataWarehouseService> warehouse = impl::createDataWarehouseService(core);
    const std::shared_ptr<IClientInfoService> clientInfo = impl::createClientInfoService(core);
    const std::shared_ptr<IAccountService> account = impl::createAccountService(core);
    const std::shared_ptr<SessionObserver> observer = std::make_shared<SessionObserver>(warehouse);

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
        REQUIRE(first.clientInfo->initializeAppClient());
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
        REQUIRE(first.observer->sessions().size() == 1);
        CHECK(first.observer->databaseStateCorrect());
        CHECK(first.observer->sessions().front().sessionId == firstSession->sessionId);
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
    REQUIRE(restarted.clientInfo->initializeAppClient());
    REQUIRE(restarted.clientInfo->initializeAppClient());
    CHECK_FALSE(restarted.account->currentSession());
    CHECK_FALSE(restarted.warehouse->isDatabaseReady(firstSession->dbId));
    if (!remember)
    {
        checkAutoLoginEvents(*restarted.account, {AutoLoginEvent::NoRememberedAccount});
    }
    else
    {
        const auto expected = changeCandidate ? AutoLoginEvent::Failed : AutoLoginEvent::SignedIn;
        checkAutoLoginEvents(*restarted.account, {AutoLoginEvent::Started, expected});
    }
    CHECK_FALSE(restarted.warehouse->isDatabaseReady("user:" + otherUserId));
    const auto restored = restarted.account->currentSession();
    if (scenario != RestartScenario::Remember)
    {
        CHECK_FALSE(restored);
        CHECK_FALSE(restarted.warehouse->isDatabaseReady(firstSession->dbId));
        CHECK(restarted.observer->sessions().empty());
        return;
    }

    REQUIRE(restored);
    CHECK(restored->userId == firstSession->userId);
    CHECK(restored->dbId == firstSession->dbId);
    CHECK_FALSE(restored->sessionId.empty());
    CHECK(restored->sessionId != firstSession->sessionId);
    REQUIRE(restarted.observer->sessions().size() == 1);
    CHECK(restarted.observer->databaseStateCorrect());
    CHECK(restarted.observer->sessions().front().sessionId == restored->sessionId);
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

TEST_CASE("AccountService reports no remembered account for an empty or failed SQLite read",
          "[AccountService][Integration]")
{
    const bool omitRememberedTable = GENERATE(false, true);
    CAPTURE(omitRememberedTable);
    const TemporaryDirectory directory;
    const ScopedStorageRoot storageRoot{directory.path};
    const AccountRuntime runtime;
    REQUIRE(runtime.clientInfo->initializeAppClient());

    if (omitRememberedTable)
    {
        REQUIRE(runtime.warehouse->closeDB("shared") == DbCloseResult::Closed);
        const auto path = ucf::utilities::FilePathUtils::utf8FromPath(directory.path / "missing-remembered-table.db");
        REQUIRE(runtime.warehouse->initializeDB(model::SqliteDBConfig("shared", path),
                    {db::schema::SettingsTable{}, LocalProfileTable{}}) == InitializeDBResult::Created);
    }

    REQUIRE(runtime.warehouse->isDatabaseReady("shared"));
    checkAutoLoginEvents(*runtime.account, {AutoLoginEvent::NoRememberedAccount});
    CHECK_FALSE(runtime.account->currentSession());
    CHECK(runtime.observer->sessions().empty());
}

TEST_CASE("AccountService retries a busy logout, keeps profiles separate and retains data across restart",
          "[AccountService][Integration][Restart]")
{
    const TemporaryDirectory directory;
    const ScopedStorageRoot storageRoot{directory.path};
    std::optional<UserSession> original;
    {
        const AccountRuntime first;
        REQUIRE(first.clientInfo->initializeAppClient());
        const auto profile = first.account->createLocalProfile();
        const auto otherProfile = first.account->createLocalProfile();
        REQUIRE(profile);
        REQUIRE(otherProfile);
        REQUIRE(*profile != *otherProfile);
        const auto otherDbId = "user:" + *otherProfile;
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
        CHECK_FALSE(first.warehouse->isDatabaseReady(otherDbId));
        CHECK(first.observer->endedSessions().empty());
        CHECK(first.warehouse->count("shared", RememberedAccountTable::TableName, {}) == 0);
        CHECK(first.warehouse->count("shared", LocalProfileTable::TableName,
            {{LocalProfileTable::AutoLoginAllowedField, 1, model::DBOperatorType::Equal}}) == 0);

        REQUIRE(first.account->logout() == LogoutResult::SignedOut);
        CHECK(reentrantObserver->duringEnded == LogoutResult::Busy);
        CHECK(reentrantObserver->sessionClearedWhenEnded);
        CHECK_FALSE(first.account->currentSession());
        CHECK_FALSE(first.warehouse->isDatabaseReady(original->dbId));
        CHECK(first.warehouse->isDatabaseReady("shared"));
        CHECK(first.account->logout() == LogoutResult::NoSession);
        REQUIRE(first.observer->endedSessions().size() == 1);
        CHECK(first.observer->databaseStateCorrect());
        CHECK(first.observer->endedSessions().front().sessionId == original->sessionId);
        CHECK_FALSE(first.warehouse->isDatabaseReady(otherDbId));
        REQUIRE(first.observer->sessions().size() == 1);

        REQUIRE(first.account->loginLocalProfile(*otherProfile, false) == LocalLoginResult::SignedIn);
        const auto otherSession = first.account->currentSession();
        REQUIRE(otherSession);
        CHECK(otherSession->userId == *otherProfile);
        CHECK(otherSession->dbId == otherDbId);
        CHECK_FALSE(first.warehouse->isDatabaseReady(original->dbId));
        CHECK(first.warehouse->count(otherDbId, UserContactTable::TableName, {}) == 0);
        REQUIRE(first.warehouse->insertIntoDatabase(otherDbId, UserContactTable::TableName,
            {UserContactTable::ContactIdField, UserContactTable::ContactFullNameField}, {{"local", "Other contact"}}));
    }

    const AccountRuntime restarted;
    REQUIRE(restarted.clientInfo->initializeAppClient());
    checkAutoLoginEvents(*restarted.account, {AutoLoginEvent::NoRememberedAccount});
    CHECK_FALSE(restarted.account->currentSession());
    CHECK(restarted.observer->sessions().empty());
    CHECK_FALSE(restarted.warehouse->isDatabaseReady(original->dbId));

    REQUIRE(restarted.account->loginLocalProfile(original->userId, false) == LocalLoginResult::SignedIn);
    const auto reopened = restarted.account->currentSession();
    REQUIRE(reopened);
    CHECK(restarted.observer->databaseStateCorrect());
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

TEST_CASE("AccountService lists local profiles across a SQLite restart",
          "[AccountService][Integration][Restart][LocalProfiles]")
{
    const TemporaryDirectory directory;
    const ScopedStorageRoot storageRoot{directory.path};
    std::vector<std::string> expected;
    {
        const AccountRuntime first;
        CHECK(first.account->listLocalProfiles().empty());
        REQUIRE(first.clientInfo->initializeAppClient());
        CHECK(first.account->listLocalProfiles().empty());

        const auto firstProfile = first.account->createLocalProfile();
        const auto secondProfile = first.account->createLocalProfile();
        REQUIRE(firstProfile);
        REQUIRE(secondProfile);
        REQUIRE(*firstProfile != *secondProfile);
        expected = {*firstProfile, *secondProfile};
        std::ranges::sort(expected);
        CHECK(first.account->listLocalProfiles() == expected);
    }

    const AccountRuntime restarted;
    REQUIRE(restarted.clientInfo->initializeAppClient());
    CHECK_FALSE(restarted.account->currentSession());
    CHECK(restarted.account->listLocalProfiles() == expected);
}

TEST_CASE("AccountService returns an empty list when the SQLite profile query fails",
          "[AccountService][Integration][LocalProfiles]")
{
    const TemporaryDirectory directory;
    const ScopedStorageRoot storageRoot{directory.path};
    const AccountRuntime runtime;
    REQUIRE(runtime.clientInfo->initializeAppClient());
    REQUIRE(runtime.warehouse->closeDB("shared") == DbCloseResult::Closed);

    // Keep the shared ID open but omit the table so SQLite rejects the profile SELECT.
    const auto otherFile = ucf::utilities::FilePathUtils::utf8FromPath(directory.path / "missing-profile-table.db");
    REQUIRE(runtime.warehouse->initializeDB(model::SqliteDBConfig("shared", otherFile), {})
            == InitializeDBResult::Created);
    REQUIRE(runtime.warehouse->isDatabaseReady("shared"));
    CHECK(runtime.account->listLocalProfiles().empty());
}
