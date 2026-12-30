#include <catch2/catch_test_macros.hpp>

#include <filesystem>

#include <ucf/CoreFramework/CoreFrameworkCreator.h>
#include <ucf/CoreFramework/ICoreFramework.h>
#include <ucf/services/AccountService/AccountServiceCreator.h>
#include <ucf/services/ClientInfoService/ClientInfoServiceCreator.h>
#include <ucf/services/ClientInfoService/IClientInfoService.h>
#include <ucf/services/DataWarehouseSchema/DataWarehouseSchemas.h>
#include <ucf/services/DataWarehouseService/DatabaseDataRecord.h>
#include <ucf/services/DataWarehouseService/DataWarehouseServiceCreator.h>
#include <ucf/services/DataWarehouseService/IDataWarehouseService.h>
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

    void onAccountSessionStarted(const AccountSession& session) override
    {
        ++opened;
        readyOnOpen = runtime.account->currentSession() == session && runtime.warehouse->isDatabaseReady(session.dbId);
    }

    void onAccountSessionEnded(const AccountSession& session, AccountSessionEndReason reason) override
    {
        ++closed;
        endReason = reason;
        releasedOnClose = !runtime.account->currentSession() && !runtime.warehouse->isDatabaseReady(session.dbId);
    }

    AccountRuntime& runtime;
    int opened = 0;
    int closed = 0;
    std::optional<AccountSessionEndReason> endReason;
    bool readyOnOpen = false;
    bool releasedOnClose = false;
};

} // namespace

TEST_CASE("AccountService creates one guest data directory and restores it and its rows after restart",
          "[AccountService][Guest][Restart]")
{
    const TemporaryDirectory storage;
    const ScopedStorageRoot storageRoot(storage.path);
    std::optional<AccountSession> firstSession;
    {
        AccountRuntime first;
        first.clientInfo->initializeAppClient();
        const auto root = dataRoot(first);
        CHECK(std::get<std::optional<AccountId>>(readLastAccountId(*first.account)) == std::nullopt);
        CHECK_FALSE(first.account->currentSession());
        CHECK_FALSE(std::filesystem::exists(root / "users"));

        const auto observer = std::make_shared<SessionObserver>(first);
        first.account->registerCallback(observer);

        REQUIRE(std::holds_alternative<AccountSession>(openGuest(*first.account)));
        firstSession = first.account->currentSession();
        REQUIRE(firstSession);
        CHECK(observer->readyOnOpen);
        CHECK(std::filesystem::is_regular_file(root / "users" / firstSession->account.id / "data.db"));
        CHECK(std::filesystem::is_regular_file(root / "shared" / "shared_database.db"));
        CHECK_FALSE(std::filesystem::exists(root / "account"));

        REQUIRE(std::holds_alternative<AccountSession>(openGuest(*first.account)));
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
    REQUIRE(std::get<std::optional<AccountId>>(readLastAccountId(*restarted.account)) == GuestAccountId);
    REQUIRE(std::holds_alternative<AccountSession>(openGuest(*restarted.account)));
    const auto restored = restarted.account->currentSession();
    REQUIRE(restored);
    CHECK(restored->account.id == firstSession->account.id);
    CHECK(restored->id != firstSession->id);
    CHECK(restarted.warehouse->count(restored->dbId, UserContactTable::TableName,
        {{UserContactTable::ContactFullNameField, "Guest contact", model::DBOperatorType::Equal}}) == 1);
}

TEST_CASE("AccountService recreates a missing guest database using its fixed ID",
          "[AccountService][Guest][Restart]")
{
    const TemporaryDirectory storage;
    const ScopedStorageRoot storageRoot(storage.path);
    AccountId id;
    std::filesystem::path path;
    {
        AccountRuntime first;
        first.clientInfo->initializeAppClient();
        REQUIRE(std::holds_alternative<AccountSession>(openGuest(*first.account)));
        REQUIRE(first.account->currentSession());
        id = first.account->currentSession()->account.id;
        path = dataRoot(first) / "users" / id / "data.db";
    }
    REQUIRE(std::filesystem::remove(path));

    AccountRuntime restarted;
    restarted.clientInfo->initializeAppClient();
    CHECK(std::get<std::optional<AccountId>>(readLastAccountId(*restarted.account)) == GuestAccountId);
    CHECK_FALSE(restarted.account->currentSession());
    CHECK_FALSE(std::filesystem::exists(path));
    REQUIRE(std::holds_alternative<AccountSession>(openGuest(*restarted.account)));
    REQUIRE(restarted.account->currentSession());
    CHECK(restarted.account->currentSession()->account.id == id);
}

TEST_CASE("AccountService sign-out clears the startup selection and preserves the guest database",
          "[AccountService][Guest][Session]")
{
    const TemporaryDirectory storage;
    const ScopedStorageRoot storageRoot(storage.path);
    AccountRuntime runtime;
    runtime.clientInfo->initializeAppClient();
    const auto observer = std::make_shared<SessionObserver>(runtime);
    runtime.account->registerCallback(observer);
    const auto session = std::get<AccountSession>(openGuest(*runtime.account));

    REQUIRE(std::holds_alternative<std::monostate>(signOutAndWait(*runtime.account)));
    CHECK_FALSE(runtime.account->currentSession());
    CHECK(observer->closed == 1);
    CHECK(observer->endReason == AccountSessionEndReason::SignedOut);
    CHECK(observer->releasedOnClose);
    CHECK(std::get<std::optional<AccountId>>(readLastAccountId(*runtime.account)) == std::nullopt);
    const auto reopened = std::get<AccountSession>(openGuest(*runtime.account));
    CHECK(reopened.account.id == GuestAccountId);
    CHECK(reopened.dbId == session.dbId);
    CHECK(reopened.id != session.id);
}
