#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <commonhead/CommonHeadFramework/ICommonHeadFramework.h>
#include <commonhead/viewmodels/AccountViewModel/AccountViewModelCreator.h>
#include <commonhead/viewmodels/AppUIViewModel/AppUIViewModelCreator.h>
#include <ucf/CoreFramework/CoreFrameworkCreator.h>
#include <ucf/CoreFramework/ICoreFramework.h>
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
#include <ucf/utilities/NotificationHelper/NotificationHelper.h>

#include "AccountTestLogin.h"
#include "AccountTestStorage.h"

namespace {

using namespace ucf::service;
using ucf::service::test::loginAndWait;
using commonHead::viewModels::AccountAutoLoginEvent;

class RecordingAppUIViewModelCallback final
    : public commonHead::viewModels::IAppUIViewModelCallback
{
public:
    void onAppConfigInitialized() override { ++readyCount; }
    void onAppConfigInitializationFailed(const std::string& reason) override
    {
        ++failureCount;
        failureReason = reason;
    }

    int readyCount = 0;
    int failureCount = 0;
    std::string failureReason;
};

constexpr auto kStartupLanguage = model::LanguageType::FRENCH;
constexpr auto kStartupTheme = model::ThemeType::Dark;
constexpr auto kSharedDatabaseId = "shared";

struct AppRuntime
{
    const std::shared_ptr<ucf::framework::ICoreFramework> core = ucf::framework::createCoreFramework();
    const std::shared_ptr<IDataWarehouseService> warehouse = impl::createDataWarehouseService(core);
    const std::shared_ptr<IClientInfoService> clientInfo = impl::createClientInfoService(core);
    const std::shared_ptr<IAccountService> account;

    explicit AppRuntime(bool registerAccount = true, std::shared_ptr<IAccountService> accountService = {})
        : account(accountService ? std::move(accountService) : impl::createAccountService(core))
    {
        core->initCoreFramework();
        core->registerService<IDataWarehouseService>(warehouse);
        core->registerService<IClientInfoService>(clientInfo);
        if (registerAccount)
        {
            core->registerService<IAccountService>(account);
        }
        core->initServices();
    }

    ~AppRuntime() { core->exitCoreFramework(); }
};

class StartupObserver final
    : public commonHead::viewModels::IAppUIViewModelCallback
    , public commonHead::viewModels::IAccountViewModelCallback
    , public IAccountServiceCallback
{
public:
    using IAccountServiceCallback::onAutoLoginEvent;

    enum class Step { ConfigReady, SessionReady, AutoLoginStarted, AutoLoginFinished };

    struct ConfigState
    {
        bool clientInfoReady;
        model::LanguageType language;
        model::ThemeType theme;
        bool sharedDatabaseReady;
        bool sessionPresent;
        bool userDatabaseReady;
    };

    struct Observation
    {
        std::vector<Step> steps;
        std::vector<AccountAutoLoginEvent> results;
        std::optional<ConfigState> config;
        std::optional<std::string> configFailure;
        std::optional<UserSession> readySession;
        bool sessionDatabaseReady = false;
    };

    StartupObserver(const AppRuntime& runtime, const std::string& userDbId)
        : mRuntime(runtime), mUserDbId(userDbId)
    {
    }

    void onAppConfigInitialized() override
    {
        const ConfigState config{
            mRuntime.clientInfo->isClientInfoReady(),
            mRuntime.clientInfo->getApplicationLanguage(),
            mRuntime.clientInfo->getCurrentThemeType(),
            mRuntime.warehouse->isDatabaseReady(kSharedDatabaseId),
            mRuntime.account->currentSession().has_value(),
            mRuntime.warehouse->isDatabaseReady(mUserDbId)
        };
        {
            std::scoped_lock lock(mMutex);
            mObservation.steps.push_back(Step::ConfigReady);
            mObservation.config = config;
        }
        mChanged.notify_all();
    }

    void onAppConfigInitializationFailed(const std::string& reason) override
    {
        {
            std::scoped_lock lock(mMutex);
            mObservation.configFailure = reason;
        }
        mChanged.notify_all();
    }

    void onUserSessionReady(const UserSession& session) override
    {
        const auto databaseReady = mRuntime.warehouse->isDatabaseReady(session.dbId);
        std::scoped_lock lock(mMutex);
        mObservation.steps.push_back(Step::SessionReady);
        mObservation.readySession = session;
        mObservation.sessionDatabaseReady = databaseReady;
    }

    void onAccountChanged() override {}

    void onAutoLoginEvent(AccountAutoLoginEvent event) override
    {
        {
            std::scoped_lock lock(mMutex);
            if (event == AccountAutoLoginEvent::Started)
            {
                mObservation.steps.push_back(Step::AutoLoginStarted);
                return;
            }
            mObservation.steps.push_back(Step::AutoLoginFinished);
            mObservation.results.push_back(event);
        }
        mChanged.notify_all();
    }

    bool waitForConfiguration()
    {
        std::unique_lock lock(mMutex);
        return mChanged.wait_for(lock, std::chrono::seconds(5), [this] {
            return mObservation.config.has_value() || mObservation.configFailure.has_value();
        });
    }

    bool waitForCompletion()
    {
        std::unique_lock lock(mMutex);
        return mChanged.wait_for(lock, std::chrono::seconds(5), [this] {
            return !mObservation.results.empty() || mObservation.configFailure.has_value();
        });
    }

    Observation observe() const
    {
        std::scoped_lock lock(mMutex);
        return mObservation;
    }

private:
    const AppRuntime& mRuntime;
    const std::string mUserDbId;
    mutable std::mutex mMutex;
    std::condition_variable mChanged;
    Observation mObservation;
};

class BusyAccountService final
    : public IAccountService
    , public ucf::utilities::NotificationHelper<IAccountServiceCallback>
{
public:
    std::string getServiceName() const override { return "BusyAccountService"; }
    std::vector<AccountInfo> listAccounts() const override { return {}; }
    std::optional<AccountInfo> getAccount(const std::string&) const override { return std::nullopt; }
    std::optional<std::string> createProfile(const std::optional<std::string>&) override { return std::nullopt; }
    void updateCurrentDisplayName(const std::optional<std::string>&, const std::string& requestId) override
    {
        fireNotification(&IAccountServiceCallback::onDisplayNameUpdateFinished, requestId, false);
    }
    void login(const std::string&, bool, const std::string& requestId) override
    {
        fireNotification(&IAccountServiceCallback::onLoginFinished, requestId, LoginResult::Failed);
    }
    LogoutResult logout() override { return LogoutResult::NoSession; }
    std::optional<UserSession> currentSession() const override { return std::nullopt; }

    void tryAutoLogin() override
    {
        fireNotification(&IAccountServiceCallback::onAutoLoginEvent, AutoLoginEvent::Busy);
    }

private:
    void initService() override {}
    void deinitService() override {}
};

enum class StartupScenario { Remembered, NotRemembered, PermissionRevoked, UserDatabaseUnavailable };

} // namespace

TEST_CASE("AppUIViewModel creator returns its public API", "[AppUIViewModel][Api]")
{
    std::shared_ptr<commonHead::viewModels::IAppUIViewModel> viewModel =
        commonHead::viewModels::impl::createAppUIViewModel(
            commonHead::ICommonHeadFrameworkWptr{});

    REQUIRE(viewModel != nullptr);
    REQUIRE(viewModel->getViewModelName() == "AppUIViewModel");
}

TEST_CASE("AppUIViewModel reports initialization failure without a framework", "[AppUIViewModel][Api]")
{
    auto viewModel = commonHead::viewModels::impl::createAppUIViewModel(
        commonHead::ICommonHeadFrameworkWptr{});
    auto callback = std::make_shared<RecordingAppUIViewModelCallback>();

    REQUIRE_NOTHROW(viewModel->registerCallback(callback));
    REQUIRE_NOTHROW(viewModel->initViewModel());
    REQUIRE(callback->readyCount == 0);
    REQUIRE(callback->failureCount == 1);
    REQUIRE(callback->failureReason.find("CommonHeadFramework") != std::string::npos);

    REQUIRE_NOTHROW(viewModel->initViewModel());
    REQUIRE(callback->readyCount == 0);
    REQUIRE(callback->failureCount == 1);
    REQUIRE_NOTHROW(viewModel->unRegisterCallback(callback));
}

TEST_CASE("AppUIViewModel reports a shared database open failure once", "[AppUIViewModel][Startup][Integration]")
{
    const test::TemporaryDirectory storage;
    const test::ScopedStorageRoot storageRoot{storage.path};
    const AppRuntime runtime;
    const auto dataRoot = ucf::utilities::FilePathUtils::pathFromUtf8(runtime.clientInfo->getAppDataStoragePath());
    REQUIRE(std::filesystem::create_directories(dataRoot / "shared" / "shared_database.db"));

    const auto commonHeadFramework = commonHead::ICommonHeadFramework::createInstance(runtime.core);
    const auto viewModel = commonHead::viewModels::impl::createAppUIViewModel(commonHeadFramework);
    const auto callback = std::make_shared<RecordingAppUIViewModelCallback>();
    viewModel->registerCallback(callback);

    viewModel->initViewModel();
    REQUIRE(callback->failureCount == 1);
    CHECK(callback->failureReason == "Shared database initialization failed");
    CHECK_FALSE(runtime.warehouse->isDatabaseReady(kSharedDatabaseId));
    CHECK_FALSE(runtime.clientInfo->isClientInfoReady());

    runtime.clientInfo->initializeAppClient();
    CHECK(callback->failureCount == 1);
    CHECK(callback->readyCount == 0);
}

TEST_CASE("AccountViewModel restores a session when requested after shared configuration is ready",
          "[AppUIViewModel][Startup][Integration]")
{
    using db::schema::LocalProfileTable;
    using db::schema::SettingsTable;
    using Step = StartupObserver::Step;

    const auto scenario = GENERATE(StartupScenario::Remembered, StartupScenario::NotRemembered,
                                   StartupScenario::PermissionRevoked, StartupScenario::UserDatabaseUnavailable);
    CAPTURE(static_cast<int>(scenario));
    const test::TemporaryDirectory storage;
    const test::ScopedStorageRoot storageRoot{storage.path};
    std::optional<UserSession> originalSession;
    std::filesystem::path userDbPath;
    {
        const AppRuntime first;
        first.clientInfo->initializeAppClient();
        REQUIRE(first.warehouse->isDatabaseReady(kSharedDatabaseId));
        const auto userId = first.account->createProfile();
        REQUIRE(userId);
        REQUIRE(loginAndWait(*first.account, *userId, scenario != StartupScenario::NotRemembered)
                == LoginResult::SignedIn);
        originalSession = first.account->currentSession();
        REQUIRE(originalSession);
        REQUIRE(first.warehouse->insertIntoDatabase(kSharedDatabaseId, SettingsTable::TableName,
            {SettingsTable::KeyField, SettingsTable::ValField},
            {{"Language", static_cast<int>(kStartupLanguage)}, {"Theme", static_cast<int>(kStartupTheme)}}));
        if (scenario == StartupScenario::PermissionRevoked)
        {
            REQUIRE(first.warehouse->updateInDatabase(kSharedDatabaseId, LocalProfileTable::TableName,
                {LocalProfileTable::AutoLoginAllowedField}, {0},
                {{LocalProfileTable::UserIdField, *userId, model::DBOperatorType::Equal}}) == 1);
        }
        userDbPath = ucf::utilities::FilePathUtils::pathFromUtf8(first.clientInfo->getAppDataStoragePath())
            / "users" / *userId / "user.db";
        REQUIRE(std::filesystem::is_regular_file(userDbPath));
    }

    if (scenario == StartupScenario::UserDatabaseUnavailable)
    {
        // SQLite cannot open a directory in place of the profile's database file.
        REQUIRE(std::filesystem::remove(userDbPath));
        REQUIRE(std::filesystem::create_directory(userDbPath));
    }

    const AppRuntime restarted;
    const auto commonHeadFramework = commonHead::ICommonHeadFramework::createInstance(restarted.core);
    const auto viewModel = commonHead::viewModels::impl::createAppUIViewModel(commonHeadFramework);
    const auto accountViewModel = commonHead::viewModels::impl::createAccountViewModel(commonHeadFramework);
    const auto observer = std::make_shared<StartupObserver>(restarted, originalSession->dbId);
    restarted.account->registerCallback(observer);
    accountViewModel->registerCallback(observer);
    viewModel->registerCallback(observer);
    CHECK_FALSE(restarted.warehouse->isDatabaseReady(kSharedDatabaseId));

    viewModel->initViewModel();
    viewModel->initViewModel();

    REQUIRE(observer->waitForConfiguration());
    const auto configured = observer->observe();
    INFO(configured.configFailure.value_or(""));
    REQUIRE_FALSE(configured.configFailure);
    REQUIRE(configured.config);
    REQUIRE(configured.steps == std::vector{Step::ConfigReady});
    CHECK(configured.config->clientInfoReady);
    CHECK(configured.config->language == kStartupLanguage);
    CHECK(configured.config->theme == kStartupTheme);
    CHECK(configured.config->sharedDatabaseReady);
    CHECK_FALSE(configured.config->sessionPresent);
    CHECK_FALSE(configured.config->userDatabaseReady);

    accountViewModel->initViewModel();
    accountViewModel->tryAutoLogin();
    REQUIRE(observer->waitForCompletion());
    const auto observed = observer->observe();

    const auto signedIn = scenario == StartupScenario::Remembered;
    std::vector<Step> expectedSteps{Step::ConfigReady};
    if (scenario != StartupScenario::NotRemembered)
    {
        expectedSteps.push_back(Step::AutoLoginStarted);
    }
    if (signedIn)
    {
        expectedSteps.push_back(Step::SessionReady);
    }
    expectedSteps.push_back(Step::AutoLoginFinished);
    CHECK(observed.steps == expectedSteps);

    const auto restored = restarted.account->currentSession();
    if (signedIn)
    {
        CHECK(observed.results == std::vector{AccountAutoLoginEvent::SignedIn});
        REQUIRE(restored);
        REQUIRE(observed.readySession);
        CHECK(observed.readySession->sessionId == restored->sessionId);
        CHECK(observed.readySession->dbId == restored->dbId);
        CHECK(observed.sessionDatabaseReady);
        CHECK(restored->userId == originalSession->userId);
        CHECK(restored->dbId == originalSession->dbId);
        CHECK(restored->sessionId != originalSession->sessionId);
        CHECK(restarted.warehouse->isDatabaseReady(restored->dbId));
    }
    else
    {
        const auto expectedResult = scenario == StartupScenario::NotRemembered
            ? AccountAutoLoginEvent::NoRememberedAccount : AccountAutoLoginEvent::Failed;
        CHECK(observed.results == std::vector{expectedResult});
        CHECK_FALSE(restored);
        CHECK_FALSE(restarted.warehouse->isDatabaseReady(originalSession->dbId));
    }
}

TEST_CASE("App configuration is ready before an explicit auto-login fails without AccountService",
          "[AppUIViewModel][Startup]")
{
    using Step = StartupObserver::Step;

    const test::TemporaryDirectory storage;
    const test::ScopedStorageRoot storageRoot{storage.path};
    const AppRuntime runtime(false);
    const auto commonHeadFramework = commonHead::ICommonHeadFramework::createInstance(runtime.core);
    const auto viewModel = commonHead::viewModels::impl::createAppUIViewModel(commonHeadFramework);
    const auto accountViewModel = commonHead::viewModels::impl::createAccountViewModel(commonHeadFramework);
    const auto observer = std::make_shared<StartupObserver>(runtime, "user:missing");
    viewModel->registerCallback(observer);
    accountViewModel->registerCallback(observer);

    viewModel->initViewModel();

    REQUIRE(observer->waitForConfiguration());
    const auto configured = observer->observe();
    CHECK_FALSE(configured.configFailure);
    CHECK(configured.steps == std::vector{Step::ConfigReady});
    CHECK(runtime.warehouse->isDatabaseReady(kSharedDatabaseId));
    const auto dataRoot = ucf::utilities::FilePathUtils::pathFromUtf8(runtime.clientInfo->getAppDataStoragePath());
    CHECK_FALSE(std::filesystem::exists(dataRoot / "shared_database.db"));

    accountViewModel->initViewModel();
    accountViewModel->tryAutoLogin();
    REQUIRE(observer->waitForCompletion());
    const auto observed = observer->observe();
    const std::vector<Step> expected{Step::ConfigReady, Step::AutoLoginFinished};
    CHECK(observed.steps == expected);
    CHECK(observed.results == std::vector{AccountAutoLoginEvent::Failed});
}

TEST_CASE("An explicit auto-login after app configuration can report Busy without Started",
          "[AppUIViewModel][Startup]")
{
    using Step = StartupObserver::Step;

    const test::TemporaryDirectory storage;
    const test::ScopedStorageRoot storageRoot{storage.path};
    const AppRuntime runtime(true, std::make_shared<BusyAccountService>());
    const auto commonHeadFramework = commonHead::ICommonHeadFramework::createInstance(runtime.core);
    const auto viewModel = commonHead::viewModels::impl::createAppUIViewModel(commonHeadFramework);
    const auto accountViewModel = commonHead::viewModels::impl::createAccountViewModel(commonHeadFramework);
    const auto observer = std::make_shared<StartupObserver>(runtime, "user:busy");
    viewModel->registerCallback(observer);
    accountViewModel->registerCallback(observer);

    viewModel->initViewModel();
    REQUIRE(observer->waitForConfiguration());
    REQUIRE(observer->observe().steps == std::vector{Step::ConfigReady});

    accountViewModel->initViewModel();
    accountViewModel->tryAutoLogin();
    REQUIRE(observer->waitForCompletion());
    const auto observed = observer->observe();
    INFO(observed.configFailure.value_or(""));
    REQUIRE_FALSE(observed.configFailure);
    const std::vector<Step> expected{Step::ConfigReady, Step::AutoLoginFinished};
    CHECK(observed.steps == expected);
    CHECK(observed.results == std::vector{AccountAutoLoginEvent::Busy});
}
