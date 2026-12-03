#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <atomic>
#include <condition_variable>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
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
#include "AccountTestAutoLogin.h"
#include "AccountTestLogin.h"
#include "AccountTestStorage.h"

namespace {

using namespace ucf::service;
using db::schema::RememberedAccountTable;
using ucf::service::test::AutoLoginEvents;
using ucf::service::test::checkAutoLoginEvents;
using ucf::service::test::kAutoLoginTimeout;
using ucf::service::test::LoginEvents;
using ucf::service::test::loginAndWait;
using ucf::service::test::nextLoginRequestId;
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

// The verifier runs on the real auto-login worker.
std::mutex verifierMutex;
AutoLoginVerifier autoLoginVerifier;

class ScopedAutoLoginVerifier
{
public:
    explicit ScopedAutoLoginVerifier(AutoLoginVerifier verify)
    {
        std::scoped_lock lock(verifierMutex);
        mPrevious = std::exchange(autoLoginVerifier, std::move(verify));
    }

    ~ScopedAutoLoginVerifier()
    {
        std::scoped_lock lock(verifierMutex);
        autoLoginVerifier = std::move(mPrevious);
    }
    ScopedAutoLoginVerifier(const ScopedAutoLoginVerifier&) = delete;
    ScopedAutoLoginVerifier& operator=(const ScopedAutoLoginVerifier&) = delete;

private:
    AutoLoginVerifier mPrevious;
};

struct VerificationProbe
{
    bool verify(const std::string& userId, bool allow = true)
    {
        if (userId != kUserId)
        {
            correctUser = false;
        }
        ++calls;
        return allow;
    }

    std::atomic<int> calls{0};
    std::atomic<bool> correctUser{true};
};

class VerificationGate
{
public:
    ~VerificationGate() { release(); }

    AutoLoginVerifier verifier(std::shared_ptr<VerificationProbe> probe) const
    {
        return [state = mState, probe = std::move(probe)](const std::string& userId) {
            probe->verify(userId);
            std::unique_lock lock(state->mutex);
            state->worker = std::this_thread::get_id();
            state->changed.notify_all();
            return state->changed.wait_for(lock, kAutoLoginTimeout, [&] { return state->released; });
        };
    }

    std::thread::id waitForWorker() const
    {
        std::unique_lock lock(mState->mutex);
        REQUIRE(mState->changed.wait_for(lock, kAutoLoginTimeout, [&] { return mState->worker.has_value(); }));
        return *mState->worker;
    }

    void release() const
    {
        {
            std::scoped_lock lock(mState->mutex);
            mState->released = true;
        }
        mState->changed.notify_all();
    }

private:
    struct State
    {
        std::mutex mutex;
        std::condition_variable changed;
        std::optional<std::thread::id> worker;
        bool released = false;
    };

    const std::shared_ptr<State> mState = std::make_shared<State>();
};

struct DeinitAccount
{
    IAccountService& account;
    ~DeinitAccount() { account.deinitComponent(); }
};

struct AccountFixture
{
    TemporaryDirectory directory;
    const std::shared_ptr<IDataWarehouseService> warehouse = impl::createDataWarehouseService({});
    const std::shared_ptr<ucf::framework::fakes::FakeCoreFramework> coreFramework =
        std::make_shared<ucf::framework::fakes::FakeCoreFramework>();
    const std::shared_ptr<ClientInfoReadySource> clientInfo = std::make_shared<ClientInfoReadySource>();
    IServicePtr registeredWarehouse = warehouse;
    std::atomic<int> warehouseLookups{0};
    std::atomic<int> dataRootLookups{0};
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
    explicit SessionObserver(std::shared_ptr<IDataWarehouseService> warehouse)
        : mWarehouse(std::move(warehouse))
    {
    }

    void onUserSessionReady(const UserSession& session) override
    {
        const auto ready = mWarehouse->isDatabaseReady(session.dbId);
        {
            std::scoped_lock lock(mMutex);
            mDatabasesReady = mDatabasesReady && ready;
            mSessions.push_back(session);
        }
        if (onReady)
        {
            onReady();
        }
    }

    std::vector<UserSession> sessions() const
    {
        std::scoped_lock lock(mMutex);
        return mSessions;
    }

    bool databasesReady() const
    {
        std::scoped_lock lock(mMutex);
        return mDatabasesReady;
    }

    std::function<void()> onReady;

private:
    const std::shared_ptr<IDataWarehouseService> mWarehouse;
    mutable std::mutex mMutex;
    std::vector<UserSession> mSessions;
    bool mDatabasesReady = true;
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
    const std::shared_ptr<VerificationProbe> verification = std::make_shared<VerificationProbe>();
    const ScopedAutoLoginVerifier authorization{
        [probe = verification](const std::string& userId) { return probe->verify(userId); }};
    const std::shared_ptr<IAccountService> account = impl::createAccountService(core);
    const std::shared_ptr<SharedDatabaseObserver> readyObserver = std::make_shared<SharedDatabaseObserver>(*warehouse);
    const std::shared_ptr<SessionObserver> sessionObserver = std::make_shared<SessionObserver>(warehouse);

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
    AutoLoginVerifier verify;
    {
        std::scoped_lock lock(verifierMutex);
        verify = autoLoginVerifier;
    }
    return verify && verify(userId);
}

TEST_CASE_METHOD(AccountFixture, "AccountService rejects invalid automatic login authorization", "[AccountService]")
{
    const bool hasVerifier = GENERATE(false, true);
    CAPTURE(hasVerifier);
    const auto verification = std::make_shared<VerificationProbe>();
    std::optional<ScopedAutoLoginVerifier> authorization;
    if (hasVerifier)
    {
        authorization.emplace([verification](const std::string& userId) {
            return verification->verify(userId, false);
        });
    }
    const auto service = impl::createAccountService(coreFramework);
    const auto observer = std::make_shared<SessionObserver>(warehouse);
    service->registerCallback(observer);
    service->initComponent();
    const DeinitAccount deinit{*service};

    clientInfo->publishSharedDatabaseReady();
    checkAutoLoginEvents(*service, {AutoLoginEvent::Started, AutoLoginEvent::Failed});

    CHECK(verification->calls.load() == (hasVerifier ? 1 : 0));
    CHECK(verification->correctUser.load());
    CHECK(dataRootLookups.load() == 0);
    CHECK_FALSE(warehouse->isDatabaseReady(kUserDbId));
    CHECK_FALSE(std::filesystem::exists(directory.path / "users"));
    CHECK_FALSE(service->currentSession());
    CHECK(observer->sessions().empty());
}

TEST_CASE_METHOD(AccountFixture, "AccountService publishes no session when the user database cannot open", "[AccountService]")
{
    const auto usersPath = directory.path / "users";
    REQUIRE(std::ofstream(usersPath).is_open());
    const auto verification = std::make_shared<VerificationProbe>();
    const ScopedAutoLoginVerifier authorization([verification](const std::string& userId) {
        return verification->verify(userId);
    });
    const auto service = impl::createAccountService(coreFramework);
    const auto observer = std::make_shared<SessionObserver>(warehouse);
    service->registerCallback(observer);
    service->initComponent();
    const DeinitAccount deinit{*service};

    clientInfo->publishSharedDatabaseReady();
    checkAutoLoginEvents(*service, {AutoLoginEvent::Started, AutoLoginEvent::Failed});

    CHECK(verification->calls.load() == 1);
    CHECK_FALSE(warehouse->isDatabaseReady(kUserDbId));
    CHECK_FALSE(service->currentSession());
    CHECK(observer->sessions().empty());

    service->deinitComponent();
    REQUIRE(std::filesystem::remove(usersPath));
    const auto restarted = impl::createAccountService(coreFramework);
    restarted->registerCallback(observer);
    restarted->initComponent();
    const DeinitAccount deinitRestarted{*restarted};
    clientInfo->publishSharedDatabaseReady();
    checkAutoLoginEvents(*restarted, {AutoLoginEvent::Started, AutoLoginEvent::SignedIn});
    CHECK(verification->calls.load() == 2);
    CHECK(verification->correctUser.load());
    CHECK(observer->databasesReady());
    CHECK(restarted->currentSession());
    CHECK(observer->sessions().size() == 1);
}

TEST_CASE_METHOD(AccountFixture, "AccountService runs one explicit restore on a worker", "[AccountService]")
{
    std::atomic<bool> sessionReadyBeforeResult = false;
    std::atomic<LogoutResult> logoutDuringReady = LogoutResult::NoSession;
    const auto service = impl::createAccountService(coreFramework);
    const auto observer = std::make_shared<SessionObserver>(warehouse);
    const std::weak_ptr<IAccountService> weakService = service;
    observer->onReady = [weakService, &logoutDuringReady] {
        if (const auto account = weakService.lock())
        {
            account->tryAutoLogin();
            logoutDuringReady = account->logout();
        }
    };
    service->registerCallback(observer);
    service->initComponent();
    const DeinitAccount deinit{*service};
    const auto verification = std::make_shared<VerificationProbe>();
    const VerificationGate gate;
    const ScopedAutoLoginVerifier authorization(gate.verifier(verification));

    clientInfo->publishSharedDatabaseReady();
    clientInfo->publishSharedDatabaseReady();
    CHECK(verification->calls.load() == 0);
    CHECK_FALSE(service->currentSession());
    CHECK_FALSE(warehouse->isDatabaseReady(kUserDbId));

    const auto events = std::make_shared<AutoLoginEvents>([weakService, observer, &sessionReadyBeforeResult](AutoLoginEvent event) {
        if (event == AutoLoginEvent::SignedIn)
        {
            sessionReadyBeforeResult = observer->sessions().size() == 1 && observer->databasesReady();
            if (const auto account = weakService.lock())
            {
                account->tryAutoLogin();
            }
        }
    });
    service->registerCallback(events);
    service->tryAutoLogin();
    const auto worker = gate.waitForWorker();
    CHECK(worker != std::this_thread::get_id());
    CHECK(events->snapshot() == std::vector{AutoLoginEvent::Started});
    service->tryAutoLogin();
    CHECK(events->snapshot() == std::vector{AutoLoginEvent::Started});
    CHECK(loginAndWait(*service, kUserId, false) == LoginResult::Failed);
    CHECK(service->logout() == LogoutResult::Busy);
    CHECK_FALSE(service->currentSession());
    CHECK_FALSE(warehouse->isDatabaseReady(kUserDbId));

    gate.release();
    const std::vector expected{AutoLoginEvent::Started, AutoLoginEvent::SignedIn};
    REQUIRE(events->wait() == expected);
    CHECK(events->threadId() == worker);
    CHECK(sessionReadyBeforeResult.load());
    CHECK(logoutDuringReady.load() == LogoutResult::Busy);
    CHECK(verification->calls.load() == 1);
    CHECK(verification->correctUser.load());

    const auto sessions = observer->sessions();
    REQUIRE(sessions.size() == 1);
    CHECK(observer->databasesReady());
    const auto session = service->currentSession();
    REQUIRE(session);
    CHECK(session->userId == kUserId);
    CHECK(session->dbId == kUserDbId);
    CHECK_FALSE(session->sessionId.empty());
    CHECK(sessions.front().sessionId == session->sessionId);

    service->deinitComponent();
    CHECK(events->snapshot() == expected);
}

TEST_CASE_METHOD(AccountFixture, "AccountService resolves the warehouse and data root on demand", "[AccountService]")
{
    registeredWarehouse.reset();
    const auto verification = std::make_shared<VerificationProbe>();
    const ScopedAutoLoginVerifier authorization([verification](const std::string& userId) {
        return verification->verify(userId);
    });
    const auto service = impl::createAccountService(coreFramework);
    CHECK(warehouseLookups.load() == 0);
    CHECK(dataRootLookups.load() == 0);
    const auto observer = std::make_shared<SessionObserver>(warehouse);
    service->registerCallback(observer);
    service->initComponent();
    const DeinitAccount deinit{*service};
    CHECK(warehouseLookups.load() == 0);
    CHECK(dataRootLookups.load() == 0);

    SECTION("Before binding the shared database")
    {
        checkAutoLoginEvents(*service, {AutoLoginEvent::Failed});
        CHECK(warehouseLookups.load() == 0);
    }

    SECTION("With no warehouse at request time")
    {
        clientInfo->publishSharedDatabaseReady();
        CHECK(warehouseLookups.load() == 0);
        checkAutoLoginEvents(*service, {AutoLoginEvent::Failed});
        CHECK(warehouseLookups.load() > 0);
        CHECK(verification->calls.load() == 0);
        CHECK(dataRootLookups.load() == 0);
        CHECK_FALSE(warehouse->isDatabaseReady(kUserDbId));
        CHECK_FALSE(service->currentSession());
        CHECK(observer->sessions().empty());
    }

    SECTION("With a warehouse that became available after initialization")
    {
        clientInfo->publishSharedDatabaseReady();
        registeredWarehouse = warehouse;
        checkAutoLoginEvents(*service, {AutoLoginEvent::Started, AutoLoginEvent::SignedIn});
        CHECK(verification->calls.load() == 1);
        CHECK(verification->correctUser.load());
        CHECK(observer->databasesReady());
        CHECK(dataRootLookups.load() == 1);
        CHECK(service->currentSession());
        CHECK(observer->sessions().size() == 1);
    }
}

TEST_CASE_METHOD(SharedDatabaseFixture, "A fresh shared database is ready with no remembered account", "[AccountService][Integration]")
{
    clientInfo->initializeAppClient();
    REQUIRE(clientInfo->isClientInfoReady());
    checkAutoLoginEvents(*account, {AutoLoginEvent::NoRememberedAccount});

    CHECK(std::filesystem::is_regular_file(sharedPath));
    CHECK(readyObserver->notifications == 1);
    CHECK(verification->calls.load() == 0);
    CHECK_FALSE(account->currentSession());
    CHECK(sessionObserver->sessions().empty());
    CHECK_FALSE(std::filesystem::exists(appDataRoot / "users"));
}

TEST_CASE_METHOD(SharedDatabaseFixture, "AccountService explicitly restores one session from an opened shared database", "[AccountService][Integration]")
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

    clientInfo->initializeAppClient();
    clientInfo->initializeAppClient();
    REQUIRE(clientInfo->isClientInfoReady());

    CHECK(readyObserver->notifications == 1);
    CHECK(verification->calls.load() == 0);
    CHECK(sessionObserver->sessions().empty());
    CHECK_FALSE(account->currentSession());
    CHECK_FALSE(warehouse->isDatabaseReady(kUserDbId));

    checkAutoLoginEvents(*account, {AutoLoginEvent::Started, AutoLoginEvent::SignedIn});
    CHECK(verification->calls.load() == 1);
    CHECK(verification->correctUser.load());
    CHECK(sessionObserver->databasesReady());
    REQUIRE(sessionObserver->sessions().size() == 1);
    const auto session = account->currentSession();
    REQUIRE(session);
    CHECK(session->userId == kUserId);
    CHECK(session->dbId == kUserDbId);
    CHECK(sessionObserver->sessions().front().sessionId == session->sessionId);
    CHECK(std::filesystem::is_regular_file(appDataRoot / "users" / kUserId / "user.db"));
}

TEST_CASE_METHOD(SharedDatabaseFixture, "Auto-login reports manual session transitions without publishing a second session",
                 "[AccountService][Integration]")
{
    clientInfo->initializeAppClient();
    REQUIRE(clientInfo->isClientInfoReady());
    const auto profile = account->createProfile();
    REQUIRE(profile);
    const auto requestId = nextLoginRequestId();
    const auto overlappingRequestId = nextLoginRequestId();
    const auto events = std::make_shared<LoginEvents>(*profile, requestId);
    const auto overlappingEvents = std::make_shared<LoginEvents>(*profile, overlappingRequestId);
    const auto overlappingAutoLogin = std::make_shared<AutoLoginEvents>();
    account->registerCallback(events);
    account->registerCallback(overlappingEvents);
    account->registerCallback(overlappingAutoLogin);
    const std::weak_ptr<IAccountService> weakAccount = account;
    sessionObserver->onReady = [weakAccount, userId = *profile, overlappingRequestId] {
        if (const auto current = weakAccount.lock())
        {
            current->tryAutoLogin();
            current->login(userId, false, overlappingRequestId);
        }
    };
    account->login(*profile, false, requestId);
    const auto completion = events->wait();
    const auto overlappingCompletion = overlappingEvents->wait();
    const auto autoLoginEvents = overlappingAutoLogin->wait();
    account->unRegisterCallback(overlappingAutoLogin);
    account->unRegisterCallback(overlappingEvents);
    account->unRegisterCallback(events);
    CHECK(overlappingCompletion.result == LoginResult::Failed);
    CHECK(autoLoginEvents == std::vector{AutoLoginEvent::Busy});
    REQUIRE(completion.result == LoginResult::SignedIn);
    CHECK(completion.thread != std::this_thread::get_id());
    CHECK(completion.sessionReady);
    checkAutoLoginEvents(*account, {AutoLoginEvent::AlreadySignedIn});
    CHECK(sessionObserver->sessions().size() == 1);
    CHECK(verification->calls.load() == 0);
}

TEST_CASE_METHOD(SharedDatabaseFixture, "A shared database open failure publishes neither readiness nor a session", "[AccountService][Integration]")
{
    REQUIRE(std::ofstream(sharedPath.parent_path()).is_open());

    clientInfo->initializeAppClient();
    CHECK_FALSE(clientInfo->isClientInfoReady());
    checkAutoLoginEvents(*account, {AutoLoginEvent::Failed});
    CHECK_FALSE(warehouse->isDatabaseReady(kSharedDbId));
    CHECK(readyObserver->notifications == 0);
    CHECK(verification->calls.load() == 0);
    CHECK_FALSE(account->currentSession());
    CHECK(sessionObserver->sessions().empty());
    CHECK_FALSE(std::filesystem::exists(appDataRoot / "users"));
}
