#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <atomic>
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
#include "AccountTestLogin.h"
#include "AccountTestStorage.h"

namespace {

using namespace ucf::service;
using db::schema::LocalProfileTable;
using db::schema::RememberedAccountTable;
using db::schema::UserContactTable;
using ucf::service::test::AutoLoginEvents;
using ucf::service::test::checkAutoLoginEvents;
using ucf::service::test::loginAndWait;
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

struct DisplayNameUpdateObserver final : IAccountServiceCallback
{
    void onUserSessionReady(const UserSession&) override {}
    void onDisplayNameUpdateFinished(const std::string& requestId, bool updated) override
    {
        results.emplace_back(requestId, updated);
    }

    std::vector<std::pair<std::string, bool>> results;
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
        CHECK_FALSE(first.account->createProfile());
        first.clientInfo->initializeAppClient();
        REQUIRE(first.clientInfo->isClientInfoReady());
        const auto profile = first.account->createProfile();
        const auto otherProfile = first.account->createProfile();
        REQUIRE(profile);
        REQUIRE(otherProfile);
        REQUIRE(*profile != *otherProfile);
        otherUserId = *otherProfile;

        const auto appDataRoot = ucf::utilities::FilePathUtils::pathFromUtf8(first.clientInfo->getAppDataStoragePath());
        const auto userDbPath = appDataRoot / "users" / *profile / "user.db";
        CHECK_FALSE(std::filesystem::exists(userDbPath));
        const std::string missingUserId = "00000000-0000-4000-8000-00000000000a";
        CHECK(loginAndWait(*first.account, missingUserId, true) == LoginResult::Failed);
        CHECK_FALSE(std::filesystem::exists(appDataRoot / "users" / missingUserId / "user.db"));
        CHECK_FALSE(first.warehouse->isDatabaseReady("user:" + missingUserId));
        CHECK_FALSE(first.account->currentSession());
        CHECK(first.observer->sessions().empty());

        REQUIRE(loginAndWait(*first.account, *profile, remember) == LoginResult::SignedIn);
        CHECK(loginAndWait(*first.account, otherUserId, true) == LoginResult::Failed);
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
            REQUIRE(first.warehouse->count("shared", LocalProfileTable::TableName,
                {{LocalProfileTable::UserIdField, otherUserId, model::DBOperatorType::Equal},
                 {LocalProfileTable::AutoLoginAllowedField, 0, model::DBOperatorType::Equal}}) == 1);
            REQUIRE(first.warehouse->updateInDatabase("shared", RememberedAccountTable::TableName,
                {RememberedAccountTable::UserIdField}, {otherUserId},
                {{RememberedAccountTable::SlotField, RememberedAccountTable::LastUsedSlot, model::DBOperatorType::Equal}}) == 1);
        }
    }

    const AccountRuntime restarted;
    CHECK_FALSE(restarted.account->currentSession());
    restarted.clientInfo->initializeAppClient();
    restarted.clientInfo->initializeAppClient();
    REQUIRE(restarted.clientInfo->isClientInfoReady());
    CHECK_FALSE(restarted.account->currentSession());
    CHECK_FALSE(restarted.warehouse->isDatabaseReady(firstSession->dbId));
    if (!remember)
    {
        checkAutoLoginEvents(*restarted.account, {AutoLoginEvent::NoRememberedAccount});
    }
    else
    {
        const auto readyBeforeResult = std::make_shared<std::atomic_bool>(false);
        const auto events = std::make_shared<AutoLoginEvents>(
            [account = restarted.account, observer = restarted.observer, readyBeforeResult](AutoLoginEvent event) {
                if (event == AutoLoginEvent::SignedIn)
                {
                    const auto current = account->currentSession();
                    const auto published = observer->sessions();
                    readyBeforeResult->store(current && published.size() == 1
                        && published.front().sessionId == current->sessionId && observer->databaseStateCorrect());
                }
            });
        restarted.account->registerCallback(events);
        restarted.account->tryAutoLogin();
        const std::vector expected{AutoLoginEvent::Started,
            changeCandidate ? AutoLoginEvent::Failed : AutoLoginEvent::SignedIn};
        REQUIRE(events->wait() == expected);
        restarted.account->unRegisterCallback(events);
        CHECK(readyBeforeResult->load() == !changeCandidate);
    }
    CHECK_FALSE(restarted.warehouse->isDatabaseReady("user:" + otherUserId));
    const auto restored = restarted.account->currentSession();
    if (scenario != RestartScenario::Remember)
    {
        CHECK_FALSE(restored);
        CHECK_FALSE(restarted.warehouse->isDatabaseReady(firstSession->dbId));
        CHECK(restarted.observer->sessions().empty());
        if (changeCandidate)
        {
            const auto appDataRoot = ucf::utilities::FilePathUtils::pathFromUtf8(
                restarted.clientInfo->getAppDataStoragePath());
            CHECK_FALSE(std::filesystem::exists(appDataRoot / "users" / otherUserId / "user.db"));

            REQUIRE(loginAndWait(*restarted.account, otherUserId, false) == LoginResult::SignedIn);
            const auto manual = restarted.account->currentSession();
            REQUIRE(manual);
            CHECK(manual->userId == otherUserId);
            REQUIRE(restarted.observer->sessions().size() == 1);
            CHECK(restarted.observer->sessions().front().sessionId == manual->sessionId);
        }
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
    runtime.clientInfo->initializeAppClient();
    REQUIRE(runtime.clientInfo->isClientInfoReady());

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
        first.clientInfo->initializeAppClient();
        REQUIRE(first.clientInfo->isClientInfoReady());
        const auto profile = first.account->createProfile();
        const auto otherProfile = first.account->createProfile();
        REQUIRE(profile);
        REQUIRE(otherProfile);
        REQUIRE(*profile != *otherProfile);
        const auto otherDbId = "user:" + *otherProfile;
        const auto reentrantObserver = std::make_shared<LogoutDuringNotification>(*first.account);
        first.account->registerCallback(reentrantObserver);

        REQUIRE(loginAndWait(*first.account, *profile, true) == LoginResult::SignedIn);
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

        REQUIRE(loginAndWait(*first.account, *otherProfile, false) == LoginResult::SignedIn);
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
    restarted.clientInfo->initializeAppClient();
    REQUIRE(restarted.clientInfo->isClientInfoReady());
    checkAutoLoginEvents(*restarted.account, {AutoLoginEvent::NoRememberedAccount});
    CHECK_FALSE(restarted.account->currentSession());
    CHECK(restarted.observer->sessions().empty());
    CHECK_FALSE(restarted.warehouse->isDatabaseReady(original->dbId));

    REQUIRE(loginAndWait(*restarted.account, original->userId, false) == LoginResult::SignedIn);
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

TEST_CASE("AccountService preserves legacy accounts and reads profile details across a SQLite restart",
          "[AccountService][Integration][Restart][Profiles]")
{
    const TemporaryDirectory directory;
    const ScopedStorageRoot storageRoot{directory.path};
    const AccountInfo legacy{"ffffffff-ffff-4fff-bfff-ffffffffffff", std::nullopt, std::nullopt, std::nullopt};
    const std::string missingId = "00000000-0000-4000-8000-000000000002";
    {
        const AccountRuntime seed;
        const auto appDataRoot = ucf::utilities::FilePathUtils::pathFromUtf8(seed.clientInfo->getAppDataStoragePath());
        const auto legacyFile = ucf::utilities::FilePathUtils::utf8FromPath(appDataRoot / "shared" / "shared_database.db");
        const model::DBTableModel legacyProfileTable(LocalProfileTable::TableName, {
            {LocalProfileTable::UserIdField, "TEXT PRIMARY KEY NOT NULL"},
            {LocalProfileTable::AutoLoginAllowedField, "INTEGER NOT NULL DEFAULT 0"},
        });
        REQUIRE(seed.warehouse->initializeDB(model::SqliteDBConfig("shared", legacyFile),
                    {legacyProfileTable, RememberedAccountTable{}}) == InitializeDBResult::Created);
        REQUIRE(seed.warehouse->insertIntoDatabase("shared", LocalProfileTable::TableName,
                    {LocalProfileTable::UserIdField, LocalProfileTable::AutoLoginAllowedField},
                    {{legacy.userId, 1}}));
        REQUIRE(seed.warehouse->insertIntoDatabase("shared", RememberedAccountTable::TableName,
                    {RememberedAccountTable::SlotField, RememberedAccountTable::UserIdField,
                     RememberedAccountTable::AutoLoginEnabledField},
                    {{RememberedAccountTable::LastUsedSlot, legacy.userId, 1}}));
    }

    const std::string displayName = "Same name";
    std::vector<AccountInfo> expected;
    {
        const AccountRuntime first;
        CHECK(first.account->listAccounts().empty());
        first.clientInfo->initializeAppClient();
        REQUIRE(first.clientInfo->isClientInfoReady());
        CHECK(first.account->listAccounts() == std::vector{legacy});
        CHECK(first.account->getAccount(legacy.userId) == std::optional{legacy});
        CHECK_FALSE(first.account->getAccount(missingId));

        const auto firstId = first.account->createProfile(displayName);
        const auto secondId = first.account->createProfile(displayName);
        REQUIRE(firstId);
        REQUIRE(secondId);
        REQUIRE(*firstId != *secondId);

        const AccountInfo firstProfile{*firstId, displayName, "profile-user", "profile@example.test"};
        const AccountInfo secondProfile{*secondId, displayName, std::nullopt, std::nullopt};
        REQUIRE(first.warehouse->updateInDatabase("shared", LocalProfileTable::TableName,
                    {LocalProfileTable::UsernameField, LocalProfileTable::EmailField},
                    {*firstProfile.username, *firstProfile.email},
                    {{LocalProfileTable::UserIdField, *firstId, model::DBOperatorType::Equal}}) == 1);
        CHECK(first.account->getAccount(*firstId) == std::optional{firstProfile});
        CHECK(first.account->getAccount(*secondId) == std::optional{secondProfile});

        expected = {legacy, firstProfile, secondProfile};
        std::ranges::sort(expected, {}, &AccountInfo::userId);
        CHECK(first.account->listAccounts() == expected);
    }

    const AccountRuntime restarted;
    restarted.clientInfo->initializeAppClient();
    REQUIRE(restarted.clientInfo->isClientInfoReady());
    CHECK_FALSE(restarted.account->currentSession());
    CHECK(restarted.account->listAccounts() == expected);
    for (const auto& profile : expected)
    {
        CHECK(restarted.account->getAccount(profile.userId) == std::optional{profile});
    }
    checkAutoLoginEvents(*restarted.account, {AutoLoginEvent::Started, AutoLoginEvent::SignedIn});
    const auto restored = restarted.account->currentSession();
    REQUIRE(restored);
    CHECK(restored->userId == legacy.userId);
}

TEST_CASE("AccountService renames only the current profile and persists the name across a SQLite restart",
          "[AccountService][Integration][Restart][Profiles]")
{
    const TemporaryDirectory directory;
    const ScopedStorageRoot storageRoot{directory.path};
    const std::string originalName{"Profile A"};
    const std::string otherName{"Profile B"};
    const std::string updatedName{"A's updated name"};
    std::optional<AccountInfo> updatedProfile;
    std::optional<AccountInfo> otherProfile;
    {
        const AccountRuntime first;
        first.clientInfo->initializeAppClient();
        REQUIRE(first.clientInfo->isClientInfoReady());
        const auto userA = first.account->createProfile(originalName);
        const auto userB = first.account->createProfile(otherName);
        REQUIRE(userA);
        REQUIRE(userB);
        REQUIRE(*userA != *userB);
        updatedProfile = AccountInfo{*userA, updatedName, std::nullopt, std::nullopt};
        otherProfile = AccountInfo{*userB, otherName, std::nullopt, std::nullopt};

        const auto observer = std::make_shared<DisplayNameUpdateObserver>();
        first.account->registerCallback(observer);
        first.account->updateCurrentDisplayName(updatedName, "signed-out");
        const AccountInfo originalProfile{*userA, originalName, std::nullopt, std::nullopt};
        CHECK(first.account->getAccount(*userA) == originalProfile);
        CHECK(first.account->getAccount(*userB) == otherProfile);

        REQUIRE(loginAndWait(*first.account, *userA, true) == LoginResult::SignedIn);
        first.account->updateCurrentDisplayName(updatedName, "rename-a");
        const std::vector<std::pair<std::string, bool>> expected{{"signed-out", false}, {"rename-a", true}};
        CHECK(observer->results == expected);
        CHECK(first.account->getAccount(*userA) == updatedProfile);
        CHECK(first.account->getAccount(*userB) == otherProfile);
        CHECK(first.observer->sessions().size() == 1);
        CHECK(first.observer->endedSessions().empty());
    }

    const AccountRuntime restarted;
    restarted.clientInfo->initializeAppClient();
    REQUIRE(restarted.clientInfo->isClientInfoReady());
    CHECK(restarted.account->getAccount(updatedProfile->userId) == updatedProfile);
    CHECK(restarted.account->getAccount(otherProfile->userId) == otherProfile);
    checkAutoLoginEvents(*restarted.account, {AutoLoginEvent::Started, AutoLoginEvent::SignedIn});
    const auto current = restarted.account->currentSession();
    REQUIRE(current);
    REQUIRE(current->userId == updatedProfile->userId);

    const auto observer = std::make_shared<DisplayNameUpdateObserver>();
    restarted.account->registerCallback(observer);
    restarted.account->updateCurrentDisplayName(std::string{}, "clear-a");
    const std::vector<std::pair<std::string, bool>> expected{{"clear-a", true}};
    CHECK(observer->results == expected);
    updatedProfile->displayName.reset();
    CHECK(restarted.account->getAccount(updatedProfile->userId) == updatedProfile);
    CHECK(restarted.account->getAccount(otherProfile->userId) == otherProfile);
}

TEST_CASE("AccountService returns empty results for a missing profile or SQLite query failure",
          "[AccountService][Integration][Profiles]")
{
    const TemporaryDirectory directory;
    const ScopedStorageRoot storageRoot{directory.path};
    const AccountRuntime runtime;
    runtime.clientInfo->initializeAppClient();
    REQUIRE(runtime.clientInfo->isClientInfoReady());
    const std::string missingId = "00000000-0000-4000-8000-000000000001";
    CHECK(runtime.account->listAccounts().empty());
    CHECK_FALSE(runtime.account->getAccount(missingId));
    REQUIRE(runtime.warehouse->closeDB("shared") == DbCloseResult::Closed);

    // Keep the shared ID open but omit the table so SQLite rejects the profile SELECT.
    const auto otherFile = ucf::utilities::FilePathUtils::utf8FromPath(directory.path / "missing-profile-table.db");
    REQUIRE(runtime.warehouse->initializeDB(model::SqliteDBConfig("shared", otherFile), {})
            == InitializeDBResult::Created);
    REQUIRE(runtime.warehouse->isDatabaseReady("shared"));
    CHECK(runtime.account->listAccounts().empty());
    CHECK_FALSE(runtime.account->getAccount(missingId));
}
