#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <thread>

#include <ucf/CoreFramework/CoreFrameworkCreator.h>
#include <ucf/CoreFramework/ICoreFramework.h>
#include <ucf/services/AccountService/AccountServiceCreator.h>
#include <ucf/services/ClientInfoService/ClientInfoServiceCreator.h>
#include <ucf/services/ClientInfoService/IClientInfoService.h>
#include <ucf/services/DataWarehouseService/DatabaseDataRecord.h>
#include <ucf/services/DataWarehouseService/DataWarehouseServiceCreator.h>
#include <ucf/utilities/FilePathUtils/FilePathUtils.h>

#include "AccountTestStorage.h"
#include "AccountTestUserData.h"

namespace {

using namespace ucf::service;
using namespace ucf::service::test;
using db::schema::AccountStartupTable;
using db::schema::UserContactTable;

struct AccountRuntime
{
    const std::shared_ptr<ucf::framework::ICoreFramework> core = ucf::framework::createCoreFramework();
    const std::shared_ptr<IDataWarehouseService> warehouse = impl::createDataWarehouseService(core);
    const std::shared_ptr<IClientInfoService> clientInfo = impl::createClientInfoService(core);
    const std::shared_ptr<IAccountService> account = impl::createAccountService(core);

    AccountRuntime()
    {
        core->initCoreFramework();
        core->registerService<IDataWarehouseService>(warehouse);
        core->registerService<IClientInfoService>(clientInfo);
        core->registerService<IAccountService>(account);
        core->initServices();
    }

    ~AccountRuntime() { core->exitCoreFramework(); }
};


std::filesystem::path dataRoot(const AccountRuntime& runtime)
{
    return ucf::utilities::FilePathUtils::pathFromUtf8(runtime.clientInfo->getAppDataStoragePath());
}

struct SessionObserver final : IAccountServiceCallback
{
    explicit SessionObserver(AccountRuntime& runtime) : runtime(runtime) {}

    void onUserSessionOpened(const UserSession& session) override
    {
        ++opened;
        readyOnOpen = runtime.account->currentSession() == session && runtime.warehouse->isDatabaseReady(session.dbId);
        closeDuringOpen = runtime.account->closeUserSession();
    }

    void onUserSessionClosed(const UserSession& session) override
    {
        ++closed;
        releasedOnClose = !runtime.account->currentSession() && !runtime.warehouse->isDatabaseReady(session.dbId);
        closeDuringClose = runtime.account->closeUserSession();
    }

    AccountRuntime& runtime;
    int opened = 0;
    int closed = 0;
    bool readyOnOpen = false;
    bool releasedOnClose = false;
    UserSessionCloseResult closeDuringOpen = UserSessionCloseResult::Failed;
    UserSessionCloseResult closeDuringClose = UserSessionCloseResult::Failed;
};

} // namespace

TEST_CASE("AccountService creates one guest data directory and restores it and its rows after restart",
          "[AccountService][Guest][Restart]")
{
    const TemporaryDirectory storage;
    const ScopedStorageRoot storageRoot(storage.path);
    std::optional<UserSession> firstSession;
    {
        AccountRuntime first;
        first.clientInfo->initializeAppClient();
        const auto root = dataRoot(first);
        CHECK(openAndWait(*first.account, true) == UserDataOpenResult::NothingToRestore);
        CHECK_FALSE(first.account->currentSession());
        CHECK_FALSE(std::filesystem::exists(root / "users"));

        const auto observer = std::make_shared<SessionObserver>(first);
        first.account->registerCallback(observer);

        REQUIRE(openAndWait(*first.account) == UserDataOpenResult::Opened);
        firstSession = first.account->currentSession();
        REQUIRE(firstSession);
        CHECK(observer->readyOnOpen);
        CHECK(observer->closeDuringOpen == UserSessionCloseResult::Busy);
        CHECK(std::filesystem::is_regular_file(root / "users" / firstSession->userDataId / "data.db"));
        CHECK(std::filesystem::is_regular_file(root / "shared" / "shared_database.db"));
        CHECK_FALSE(std::filesystem::exists(root / "account"));

        REQUIRE(openAndWait(*first.account) == UserDataOpenResult::Opened);
        CHECK(first.account->currentSession() == firstSession);
        CHECK(observer->opened == 1);
        const auto dbId = first.clientInfo->getSharedDatabaseId();
        REQUIRE(dbId);
        CHECK(first.warehouse->count(*dbId, AccountStartupTable::TableName, {}) == 1);
        REQUIRE(first.warehouse->insertIntoDatabase(firstSession->dbId, UserContactTable::TableName,
            {UserContactTable::ContactIdField, UserContactTable::ContactFullNameField}, {{"local", "Guest contact"}}));
    }
    AccountRuntime restarted;
    restarted.clientInfo->initializeAppClient();
    CHECK_FALSE(restarted.account->currentSession());
    REQUIRE(openAndWait(*restarted.account, true) == UserDataOpenResult::Opened);
    const auto restored = restarted.account->currentSession();
    REQUIRE(restored);
    CHECK(restored->userDataId == firstSession->userDataId);
    CHECK(restored->sessionId != firstSession->sessionId);
    CHECK(restarted.warehouse->count(restored->dbId, UserContactTable::TableName,
        {{UserContactTable::ContactFullNameField, "Guest contact", model::DBOperatorType::Equal}}) == 1);
}

TEST_CASE("AccountService leaves a missing guest database unopened until entry is requested",
          "[AccountService][Guest][Restart]")
{
    const TemporaryDirectory storage;
    const ScopedStorageRoot storageRoot(storage.path);
    UserDataId id;
    std::filesystem::path path;
    {
        AccountRuntime first;
        first.clientInfo->initializeAppClient();
        REQUIRE(openAndWait(*first.account) == UserDataOpenResult::Opened);
        REQUIRE(first.account->currentSession());
        id = first.account->currentSession()->userDataId;
        path = dataRoot(first) / "users" / id / "data.db";
    }
    REQUIRE(std::filesystem::remove(path));

    AccountRuntime restarted;
    restarted.clientInfo->initializeAppClient();
    CHECK(openAndWait(*restarted.account, true) == UserDataOpenResult::Failed);
    CHECK_FALSE(restarted.account->currentSession());
    CHECK_FALSE(std::filesystem::exists(path));
    REQUIRE(openAndWait(*restarted.account) == UserDataOpenResult::Opened);
    REQUIRE(restarted.account->currentSession());
    CHECK(restarted.account->currentSession()->userDataId == id);
}

TEST_CASE("AccountService keeps the guest session when its database is busy and closes on retry",
          "[AccountService][Guest][Session]")
{
    const TemporaryDirectory storage;
    const ScopedStorageRoot storageRoot(storage.path);
    AccountRuntime runtime;
    runtime.clientInfo->initializeAppClient();
    const auto observer = std::make_shared<SessionObserver>(runtime);
    runtime.account->registerCallback(observer);
    REQUIRE(openAndWait(*runtime.account) == UserDataOpenResult::Opened);
    const auto session = runtime.account->currentSession();
    REQUIRE(session);
    std::optional<UserSessionCloseResult> closeDuringRead;
    runtime.warehouse->fetchFromDatabase(session->dbId, UserContactTable::TableName, {UserContactTable::ContactIdField}, {},
        [&](const model::DatabaseDataRecords&) { closeDuringRead = runtime.account->closeUserSession(); });
    CHECK(closeDuringRead == UserSessionCloseResult::Busy);
    CHECK(runtime.account->currentSession() == session);
    CHECK(observer->closed == 0);
    REQUIRE(runtime.account->closeUserSession() == UserSessionCloseResult::Closed);
    CHECK(observer->closed == 1);
    CHECK(observer->releasedOnClose);
    CHECK(observer->closeDuringClose == UserSessionCloseResult::Busy);
    REQUIRE(openAndWait(*runtime.account, true) == UserDataOpenResult::NothingToRestore);
    REQUIRE(openAndWait(*runtime.account) == UserDataOpenResult::Opened);
    REQUIRE(runtime.account->currentSession());
    CHECK(runtime.account->currentSession()->userDataId == session->userDataId);
    CHECK(runtime.account->currentSession()->sessionId != session->sessionId);
}
