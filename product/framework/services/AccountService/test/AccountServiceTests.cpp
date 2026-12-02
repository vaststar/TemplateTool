#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <typeindex>
#include <utility>
#include <vector>

#include <fakes/ucf/CoreFramework/FakeCoreFramework.h>
#include <fakes/ucf/services/FakeClientInfoService.h>
#include <ucf/CoreFramework/CoreFrameworkCreator.h>
#include <ucf/services/AccountService/AccountServiceCreator.h>
#include <ucf/services/AccountService/IAccountService.h>
#include <ucf/services/ClientInfoService/ClientInfoServiceCreator.h>
#include <ucf/services/ClientInfoService/IClientInfoService.h>
#include <ucf/services/DataWarehouseSchema/DataWarehouseSchemas.h>
#include <ucf/services/DataWarehouseService/DatabaseConfig.h>
#include <ucf/services/DataWarehouseService/DatabaseDataValue.h>
#include <ucf/services/DataWarehouseService/DataWarehouseServiceCreator.h>
#include <ucf/services/DataWarehouseService/IDataWarehouseService.h>
#include <ucf/utilities/FilePathUtils/FilePathUtils.h>

#include "AccountManager.h"
#include "AccountTestStorage.h"

namespace {

using namespace ucf::service;
using db::schema::RememberedAccountTable;
using ucf::service::test::ScopedStorageRoot;
using ucf::service::test::TemporaryDirectory;

constexpr auto kSharedDbId = "shared";
constexpr auto kUserId = "00000000-0000-4000-8000-00000000000a";
const std::string kUserDbId = std::string("user:") + kUserId;

class ClientInfoReadySource final : public fakes::FakeClientInfoService
{
public:
    void publishSharedDatabaseReady()
    {
        fireNotification(&IClientInfoServiceCallback::onSharedDatabaseReady, std::string{kSharedDbId});
    }
};

using AutoLoginVerifier = std::function<bool(const std::string&)>;

// Shared-database readiness invokes the verifier synchronously on the test thread.
thread_local AutoLoginVerifier autoLoginVerifier;

class ScopedAutoLoginVerifier
{
public:
    explicit ScopedAutoLoginVerifier(AutoLoginVerifier verify)
        : mPrevious(std::exchange(autoLoginVerifier, std::move(verify)))
    {
    }

    ~ScopedAutoLoginVerifier() { autoLoginVerifier = std::move(mPrevious); }
    ScopedAutoLoginVerifier(const ScopedAutoLoginVerifier&) = delete;
    ScopedAutoLoginVerifier& operator=(const ScopedAutoLoginVerifier&) = delete;

private:
    AutoLoginVerifier mPrevious;
};

struct AccountFixture
{
    TemporaryDirectory directory;
    const std::shared_ptr<IDataWarehouseService> warehouse = impl::createDataWarehouseService({});
    const std::shared_ptr<ucf::framework::fakes::FakeCoreFramework> coreFramework =
        std::make_shared<ucf::framework::fakes::FakeCoreFramework>();
    const std::shared_ptr<ClientInfoReadySource> clientInfo = std::make_shared<ClientInfoReadySource>();
    IServicePtr registeredWarehouse = warehouse;
    int warehouseLookups = 0;
    int dataRootLookups = 0;
    std::unique_ptr<trompeloeil::expectation> warehouseLookup;
    std::unique_ptr<trompeloeil::expectation> clientInfoLookup;
    std::unique_ptr<trompeloeil::expectation> dataRootLookup;

    AccountFixture()
    {
        warehouseLookup = NAMED_ALLOW_CALL(*coreFramework, getServiceInternal(ANY(std::type_index)))
            .WITH(_1 == std::type_index(typeid(IDataWarehouseService)))
            .LR_SIDE_EFFECT(++warehouseLookups)
            .LR_RETURN(registeredWarehouse);
        clientInfoLookup = NAMED_ALLOW_CALL(*coreFramework, getServiceInternal(ANY(std::type_index)))
            .WITH(_1 == std::type_index(typeid(IClientInfoService)))
            .LR_RETURN(clientInfo);
        const auto appDataRoot = ucf::utilities::FilePathUtils::utf8FromPath(directory.path);
        dataRootLookup = NAMED_ALLOW_CALL(*clientInfo, getAppDataStoragePath())
            .LR_SIDE_EFFECT(++dataRootLookups)
            .RETURN(appDataRoot);
        const auto sharedPath = directory.path / "shared" / "shared_database.db";
        const model::SqliteDBConfig config(kSharedDbId, ucf::utilities::FilePathUtils::utf8FromPath(sharedPath));
        REQUIRE(warehouse->initializeDB(config, db::schema::sharedDatabaseTables()) == InitializeDBResult::Created);
        REQUIRE(warehouse->insertIntoDatabase(kSharedDbId, RememberedAccountTable::TableName,
            {RememberedAccountTable::SlotField, RememberedAccountTable::UserIdField,
             RememberedAccountTable::AutoLoginEnabledField},
            {{RememberedAccountTable::LastUsedSlot, kUserId, 1}}));
    }
};

struct SessionObserver final : IAccountServiceCallback
{
    explicit SessionObserver(IDataWarehouseService& warehouse) : warehouse(warehouse) {}

    void onUserSessionReady(const UserSession& session) override
    {
        CHECK(warehouse.isDatabaseReady(session.dbId));
        sessions.push_back(session);
    }

    IDataWarehouseService& warehouse;
    std::vector<UserSession> sessions;
};

struct SharedDatabaseObserver final : IClientInfoServiceCallback
{
    explicit SharedDatabaseObserver(IDataWarehouseService& warehouse) : warehouse(warehouse) {}

    void onClientInfoReady() override {}
    void onClientThemeChanged(model::ThemeType) override {}
    void onSharedDatabaseReady(const std::string& dbId) override
    {
        CHECK(dbId == kSharedDbId);
        CHECK(warehouse.count(dbId, RememberedAccountTable::TableName, {}) >= 0);
        ++notifications;
    }

    IDataWarehouseService& warehouse;
    int notifications = 0;
};

struct SharedDatabaseFixture
{
    TemporaryDirectory directory;
    const ScopedStorageRoot storageRoot{directory.path};
    const std::shared_ptr<ucf::framework::ICoreFramework> core = ucf::framework::createCoreFramework();
    const std::shared_ptr<IDataWarehouseService> warehouse = impl::createDataWarehouseService(core);
    const std::shared_ptr<IClientInfoService> clientInfo = impl::createClientInfoService(core);
    const std::filesystem::path appDataRoot =
        ucf::utilities::FilePathUtils::pathFromUtf8(clientInfo->getAppDataStoragePath());
    const std::filesystem::path sharedPath = appDataRoot / "shared" / "shared_database.db";
    int authorizationChecks = 0;
    const ScopedAutoLoginVerifier authorization{
        [this](const std::string& userId) {
            ++authorizationChecks;
            CHECK(userId == kUserId);
            return true;
        }};
    const std::shared_ptr<IAccountService> account = impl::createAccountService(core);
    const std::shared_ptr<SharedDatabaseObserver> readyObserver = std::make_shared<SharedDatabaseObserver>(*warehouse);
    const std::shared_ptr<SessionObserver> sessionObserver = std::make_shared<SessionObserver>(*warehouse);

    SharedDatabaseFixture()
    {
        core->initCoreFramework();
        core->registerService<IDataWarehouseService>(warehouse);
        core->registerService<IClientInfoService>(clientInfo);
        core->registerService<IAccountService>(account);
        clientInfo->registerCallback(readyObserver);
        account->registerCallback(sessionObserver);
        core->initServices();
    }

    ~SharedDatabaseFixture() { core->exitCoreFramework(); }
};

} // namespace

// AccountServiceImplForTests uses this definition in place of the production verifier.
bool ucf::service::AccountManager::verifyAutoLogin(const std::string& userId) const
{
    return autoLoginVerifier && autoLoginVerifier(userId);
}

TEST_CASE_METHOD(AccountFixture, "AccountService rejects invalid automatic login authorization", "[AccountService]")
{
    const bool hasVerifier = GENERATE(false, true);
    CAPTURE(hasVerifier);
    int authorizationChecks = 0;
    std::optional<ScopedAutoLoginVerifier> authorization;
    if (hasVerifier)
    {
        authorization.emplace([&](const std::string& userId) {
            ++authorizationChecks;
            CHECK(userId == kUserId);
            return false;
        });
    }
    const auto service = impl::createAccountService(coreFramework);
    const auto observer = std::make_shared<SessionObserver>(*warehouse);
    service->registerCallback(observer);
    service->initComponent();

    clientInfo->publishSharedDatabaseReady();

    CHECK(authorizationChecks == (hasVerifier ? 1 : 0));
    CHECK(dataRootLookups == 0);
    CHECK_FALSE(warehouse->isDatabaseReady(kUserDbId));
    CHECK_FALSE(std::filesystem::exists(directory.path / "users"));
    CHECK_FALSE(service->currentSession());
    CHECK(observer->sessions.empty());
}

TEST_CASE_METHOD(AccountFixture, "AccountService publishes no session when the user database cannot open", "[AccountService]")
{
    const auto usersPath = directory.path / "users";
    REQUIRE(std::ofstream(usersPath).is_open());
    int authorizationChecks = 0;
    const ScopedAutoLoginVerifier authorization([&](const std::string& userId) {
        ++authorizationChecks;
        CHECK(userId == kUserId);
        return true;
    });
    const auto service = impl::createAccountService(coreFramework);
    const auto observer = std::make_shared<SessionObserver>(*warehouse);
    service->registerCallback(observer);
    service->initComponent();

    clientInfo->publishSharedDatabaseReady();

    CHECK(authorizationChecks == 1);
    CHECK_FALSE(warehouse->isDatabaseReady(kUserDbId));
    CHECK_FALSE(service->currentSession());
    CHECK(observer->sessions.empty());

    REQUIRE(std::filesystem::remove(usersPath));
    clientInfo->publishSharedDatabaseReady();
    CHECK(authorizationChecks == 2);
    CHECK(service->currentSession());
    CHECK(observer->sessions.size() == 1);
}

TEST_CASE_METHOD(AccountFixture, "AccountService publishes one session for repeated shared database readiness", "[AccountService]")
{
    int authorizationChecks = 0;
    const ScopedAutoLoginVerifier authorization([&](const std::string& userId) {
        CHECK(userId == kUserId);
        if (++authorizationChecks == 1)
        {
            clientInfo->publishSharedDatabaseReady();
        }
        return true;
    });
    const auto service = impl::createAccountService(coreFramework);
    const auto observer = std::make_shared<SessionObserver>(*warehouse);
    service->registerCallback(observer);
    service->initComponent();

    clientInfo->publishSharedDatabaseReady();
    clientInfo->publishSharedDatabaseReady();

    CHECK(authorizationChecks == 1);
    REQUIRE(observer->sessions.size() == 1);
    const auto session = service->currentSession();
    REQUIRE(session);
    CHECK(session->userId == kUserId);
    CHECK(session->dbId == kUserDbId);
    CHECK_FALSE(session->sessionId.empty());
    CHECK(observer->sessions.front().sessionId == session->sessionId);
}

TEST_CASE_METHOD(AccountFixture, "AccountService resolves the warehouse and data root on demand", "[AccountService]")
{
    registeredWarehouse.reset();
    int authorizationChecks = 0;
    const ScopedAutoLoginVerifier authorization([&](const std::string& userId) {
        ++authorizationChecks;
        CHECK(userId == kUserId);
        return true;
    });
    const auto service = impl::createAccountService(coreFramework);
    CHECK(warehouseLookups == 0);
    CHECK(dataRootLookups == 0);
    const auto observer = std::make_shared<SessionObserver>(*warehouse);
    service->registerCallback(observer);
    service->initComponent();
    CHECK(warehouseLookups == 0);
    CHECK(dataRootLookups == 0);

    clientInfo->publishSharedDatabaseReady();

    CHECK(warehouseLookups > 0);
    CHECK(authorizationChecks == 0);
    CHECK(dataRootLookups == 0);
    CHECK_FALSE(warehouse->isDatabaseReady(kUserDbId));
    CHECK_FALSE(service->currentSession());
    CHECK(observer->sessions.empty());

    registeredWarehouse = warehouse;
    clientInfo->publishSharedDatabaseReady();

    CHECK(authorizationChecks == 1);
    CHECK(dataRootLookups == 1);
    CHECK(service->currentSession());
    CHECK(observer->sessions.size() == 1);
}

TEST_CASE_METHOD(SharedDatabaseFixture, "A fresh shared database is ready with no remembered account", "[AccountService][Integration]")
{
    REQUIRE(clientInfo->initializeSharedDatabase());

    CHECK(std::filesystem::is_regular_file(sharedPath));
    CHECK(readyObserver->notifications == 1);
    CHECK(authorizationChecks == 0);
    CHECK_FALSE(account->currentSession());
    CHECK(sessionObserver->sessions.empty());
    CHECK_FALSE(std::filesystem::exists(appDataRoot / "users"));
}

TEST_CASE_METHOD(SharedDatabaseFixture, "Shared database readiness restores one session via AccountService", "[AccountService][Integration]")
{
    const bool keepOpen = GENERATE(false, true);
    CAPTURE(keepOpen);
    const model::SqliteDBConfig config(kSharedDbId, ucf::utilities::FilePathUtils::utf8FromPath(sharedPath));
    REQUIRE(warehouse->initializeDB(config, db::schema::sharedDatabaseTables()) == InitializeDBResult::Created);
    REQUIRE(warehouse->insertIntoDatabase(kSharedDbId, RememberedAccountTable::TableName,
        {RememberedAccountTable::SlotField, RememberedAccountTable::UserIdField,
         RememberedAccountTable::AutoLoginEnabledField},
        {{RememberedAccountTable::LastUsedSlot, kUserId, 1}}));
    if (!keepOpen)
    {
        REQUIRE(warehouse->closeDB(kSharedDbId) == DbCloseResult::Closed);
    }
    CHECK(readyObserver->notifications == 0);
    CHECK_FALSE(account->currentSession());

    REQUIRE(clientInfo->initializeSharedDatabase());
    REQUIRE(clientInfo->initializeSharedDatabase());

    CHECK(readyObserver->notifications == 1);
    CHECK(authorizationChecks == 1);
    REQUIRE(sessionObserver->sessions.size() == 1);
    const auto session = account->currentSession();
    REQUIRE(session);
    CHECK(session->userId == kUserId);
    CHECK(session->dbId == kUserDbId);
    CHECK(sessionObserver->sessions.front().sessionId == session->sessionId);
    CHECK(std::filesystem::is_regular_file(appDataRoot / "users" / kUserId / "user.db"));
}

TEST_CASE_METHOD(SharedDatabaseFixture, "A shared database open failure publishes neither readiness nor a session", "[AccountService][Integration]")
{
    REQUIRE(std::ofstream(sharedPath.parent_path()).is_open());

    CHECK_FALSE(clientInfo->initializeSharedDatabase());
    CHECK_FALSE(warehouse->isDatabaseReady(kSharedDbId));
    CHECK(readyObserver->notifications == 0);
    CHECK(authorizationChecks == 0);
    CHECK_FALSE(account->currentSession());
    CHECK(sessionObserver->sessions.empty());
    CHECK_FALSE(std::filesystem::exists(appDataRoot / "users"));
}
