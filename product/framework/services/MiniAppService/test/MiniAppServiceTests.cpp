#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <memory>
#include <vector>

#include <fakes/ucf/CoreFramework/FakeCoreFramework.h>
#include <ucf/CoreFramework/CoreFrameworkCreator.h>
#include <ucf/CoreFramework/ICoreFramework.h>
#include <ucf/services/AccountService/AccountServiceCreator.h>
#include <ucf/services/AccountService/IAccountService.h>
#include <ucf/services/ClientInfoService/ClientInfoServiceCreator.h>
#include <ucf/services/ClientInfoService/IClientInfoService.h>
#include <ucf/services/DataWarehouseService/DataWarehouseServiceCreator.h>
#include <ucf/services/DataWarehouseService/IDataWarehouseService.h>
#include <ucf/services/MiniAppService/MiniAppServiceCreator.h>
#include <ucf/services/MiniAppService/IMiniAppService.h>
#include <ucf/utilities/FilePathUtils/FilePathUtils.h>

#include "AccountTestUserData.h"
#include "AccountTestStorage.h"

namespace {

using namespace ucf::service;
using ucf::service::test::openAndWait;
using ucf::service::test::openSeededGuest;
using ucf::utilities::FilePathUtils;
namespace fs = std::filesystem;

struct MiniAppRuntime
{
    const std::shared_ptr<ucf::framework::ICoreFramework> core = ucf::framework::createCoreFramework();
    const std::shared_ptr<IDataWarehouseService> warehouse = impl::createDataWarehouseService(core);
    const std::shared_ptr<IClientInfoService> client = impl::createClientInfoService(core);
    const std::shared_ptr<IAccountService> account = impl::createAccountService(core);
    const std::shared_ptr<IMiniAppService> miniApps = impl::createMiniAppService(core);

    MiniAppRuntime()
    {
        core->initCoreFramework();
        core->registerService<IDataWarehouseService>(warehouse);
        core->registerService<IClientInfoService>(client);
        core->registerService<IAccountService>(account);
        core->registerService<IMiniAppService>(miniApps);
        core->initServices();
    }

    ~MiniAppRuntime() { core->exitCoreFramework(); }
};

struct MiniAppSessionObserver final : IMiniAppServiceCallback
{
    explicit MiniAppSessionObserver(const IMiniAppService& service) : service(service) {}

    void onMiniAppSessionEnded(const std::string& sessionId) override
    {
        CHECK_FALSE(service.isRuntimeSessionCurrent(sessionId));
        endedSessions.push_back(sessionId);
    }

    const IMiniAppService& service;
    std::vector<std::string> endedSessions;
};

} // namespace

TEST_CASE("MiniAppService can be created through its public creator", "[MiniAppService]")
{
    auto fakeCoreFramework = std::make_shared<ucf::framework::fakes::FakeCoreFramework>();
    REQUIRE(fakeCoreFramework != nullptr);

    auto service = ucf::service::impl::createMiniAppService(fakeCoreFramework);
    REQUIRE(service != nullptr);
    REQUIRE(service->getServiceName() == "MiniAppService");
}

TEST_CASE("MiniAppService shares packages and isolates persistent folders by user data", "[MiniAppService][Integration]")
{
    const test::TemporaryDirectory temporary;
    const test::ScopedStorageRoot storage{temporary.path};
#if defined(__linux__)
    const test::ScopedStorageRoot cache{temporary.path / "cache", "XDG_CACHE_HOME"};
#endif
    const MiniAppRuntime runtime;
    runtime.client->initializeAppClient();
    REQUIRE(runtime.client->isClientInfoReady());
    constexpr auto appId = "test.miniapp";
    const auto source = temporary.path / appId;
    REQUIRE(fs::create_directories(source));
    std::ofstream(source / "manifest.json") <<
        R"({"id":"test.miniapp","name":"Mini app","version":"1.0","entry":"start.html","permissions":["system.getInfo"]})";
    std::ofstream(source / "start.html") << "<!doctype html><title>Mini app</title>";
    runtime.miniApps->installFromDirectory(FilePathUtils::utf8FromPath(source));
    REQUIRE(runtime.miniApps->getApp(appId));
    const auto sharedPackage = runtime.miniApps->getAppPackageDir(appId);
    REQUIRE(fs::is_directory(FilePathUtils::pathFromUtf8(sharedPackage)));
    const auto appData = fs::weakly_canonical(FilePathUtils::pathFromUtf8(runtime.client->getAppDataStoragePath()));
    const auto appCache = fs::weakly_canonical(FilePathUtils::pathFromUtf8(runtime.client->getAppCacheStoragePath()));
    CHECK(fs::weakly_canonical(FilePathUtils::pathFromUtf8(sharedPackage))
        == appData / "shared" / "mini_app" / "packages" / appId);
    CHECK_FALSE(runtime.miniApps->prepareLaunch(appId));
    CHECK(runtime.miniApps->getAppStorageDir(appId).empty());
    CHECK(runtime.miniApps->getAppCacheDir(appId).empty());

    const auto observer = std::make_shared<MiniAppSessionObserver>(*runtime.miniApps);
    runtime.miniApps->registerCallback(observer);
    REQUIRE(openAndWait(*runtime.account) == UserDataOpenResult::Opened);
    REQUIRE(runtime.account->currentSession());
    const auto accountA = runtime.account->currentSession()->userDataId;
    const std::string accountB = accountA != "00000000-0000-4000-8000-000000000001"
        ? "00000000-0000-4000-8000-000000000001" : "00000000-0000-4000-8000-000000000002";
    const auto a = runtime.miniApps->prepareLaunch(appId);
    REQUIRE(a);
    const auto sessionA = runtime.account->currentSession();
    REQUIRE(sessionA);
    CHECK(a->appId == appId);
    CHECK(a->appName == "Mini app");
    CHECK(a->entry == "start.html");
    CHECK(a->packageDir == sharedPackage);
    CHECK(a->permissions == std::vector<std::string>{"system.getInfo"});
    CHECK(a->sessionId == sessionA->sessionId);
    CHECK(a->hostAppVersion == runtime.client->getApplicationVersion().toString());
#if defined(__APPLE__)
    CHECK(a->platform == "macos");
#elif defined(_WIN32)
    CHECK(a->platform == "windows");
#elif defined(__linux__)
    CHECK(a->platform == "linux");
#endif
    CHECK(runtime.miniApps->isRuntimeSessionCurrent(a->sessionId));
    CHECK_FALSE(runtime.miniApps->prepareLaunch("../miniapp"));
    CHECK(runtime.miniApps->getAppStorageDir("../miniapp").empty());
    const auto aData = FilePathUtils::pathFromUtf8(a->webViewDataFolder);
    CHECK(aData == appData / "users" / accountA / "mini_app" / "storage" / appId / "webview");
    CHECK(FilePathUtils::pathFromUtf8(runtime.miniApps->getAppCacheDir(appId))
        == appCache / "users" / accountA / "mini_app" / appId);
    std::ofstream(aData / "marker") << "A";

    REQUIRE(runtime.account->closeUserSession() == UserSessionCloseResult::Closed);
    CHECK(observer->endedSessions == std::vector{a->sessionId});
    CHECK_FALSE(runtime.miniApps->prepareLaunch(appId));
    REQUIRE(openSeededGuest(*runtime.account, *runtime.warehouse, *runtime.client, accountB) == UserDataOpenResult::Opened);
    const auto b = runtime.miniApps->prepareLaunch(appId);
    REQUIRE(b);
    const auto bData = FilePathUtils::pathFromUtf8(b->webViewDataFolder);
    CHECK(bData == appData / "users" / accountB / "mini_app" / "storage" / appId / "webview");
    CHECK(FilePathUtils::pathFromUtf8(runtime.miniApps->getAppCacheDir(appId))
        == appCache / "users" / accountB / "mini_app" / appId);
    CHECK_FALSE(fs::exists(bData / "marker"));
    CHECK_FALSE(runtime.miniApps->isRuntimeSessionCurrent(a->sessionId));
    CHECK(runtime.miniApps->isRuntimeSessionCurrent(b->sessionId));
    CHECK(b->packageDir == a->packageDir);
    std::ofstream(bData / "marker") << "B";

    REQUIRE(runtime.account->closeUserSession() == UserSessionCloseResult::Closed);
    REQUIRE(openSeededGuest(*runtime.account, *runtime.warehouse, *runtime.client, accountA) == UserDataOpenResult::Opened);
    const auto reopened = runtime.miniApps->prepareLaunch(appId);
    REQUIRE(reopened);
    CHECK(reopened->sessionId != a->sessionId);
    CHECK(runtime.miniApps->isRuntimeSessionCurrent(reopened->sessionId));
    CHECK(reopened->webViewDataFolder == a->webViewDataFolder);
    CHECK_FALSE(runtime.miniApps->isRuntimeSessionCurrent(b->sessionId));
    std::string marker;
    std::ifstream(aData / "marker") >> marker;
    CHECK(marker == "A");
    runtime.miniApps->uninstall(appId);
    CHECK_FALSE(fs::exists(FilePathUtils::pathFromUtf8(sharedPackage)));
    CHECK(fs::exists(aData / "marker"));
    CHECK(fs::exists(bData / "marker"));
}
