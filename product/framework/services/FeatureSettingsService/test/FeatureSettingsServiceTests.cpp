#include <catch2/catch_test_macros.hpp>

#include <memory>
#include <string>
#include <vector>

#include <fakes/ucf/CoreFramework/FakeCoreFramework.h>
#include <ucf/CoreFramework/CoreFrameworkCreator.h>
#include <ucf/CoreFramework/ICoreFramework.h>
#include <ucf/services/AccountService/AccountServiceCreator.h>
#include <ucf/services/AccountService/IAccountService.h>
#include <ucf/services/ClientInfoService/ClientInfoServiceCreator.h>
#include <ucf/services/ClientInfoService/IClientInfoService.h>
#include <ucf/services/DataWarehouseSchema/DataWarehouseSchemas.h>
#include <ucf/services/DataWarehouseService/DatabaseDataValue.h>
#include <ucf/services/DataWarehouseService/DataWarehouseServiceCreator.h>
#include <ucf/services/DataWarehouseService/IDataWarehouseService.h>
#include <ucf/services/FeatureSettingsService/FeatureSettingsServiceCreator.h>
#include <ucf/services/FeatureSettingsService/IFeatureSettingsService.h>

#include "AccountTestUserData.h"
#include "AccountTestStorage.h"

namespace {

using namespace ucf::service;
using ucf::service::test::openAndWait;
using ucf::service::test::openSeededGuest;

struct Settings
{
    model::ScreenshotFeatureSettings screenshot;
    model::RecordingFeatureSettings recording;
};

Settings readSettings(const IFeatureSettingsService& service)
{
    return {service.getScreenshotSettings(), service.getRecordingSettings()};
}

void checkSettings(const Settings& actual, const Settings& expected)
{
    CHECK(actual.screenshot.outputDirectory == expected.screenshot.outputDirectory);
    CHECK(actual.screenshot.imageFormat == expected.screenshot.imageFormat);
    CHECK(actual.screenshot.jpegQuality == expected.screenshot.jpegQuality);
    CHECK(actual.screenshot.captureDelay == expected.screenshot.captureDelay);
    CHECK(actual.screenshot.addTimestamp == expected.screenshot.addTimestamp);
    CHECK(actual.recording.outputDirectory == expected.recording.outputDirectory);
    CHECK(actual.recording.videoFormat == expected.recording.videoFormat);
    CHECK(actual.recording.framesPerSecond == expected.recording.framesPerSecond);
    CHECK(actual.recording.enableMicrophone == expected.recording.enableMicrophone);
    CHECK(actual.recording.enableSystemAudio == expected.recording.enableSystemAudio);
    CHECK(actual.recording.micDeviceId == expected.recording.micDeviceId);
    CHECK(actual.recording.systemAudioDeviceId == expected.recording.systemAudioDeviceId);
}

class SettingsObserver final : public IFeatureSettingsServiceCallback
{
public:
    explicit SettingsObserver(const IFeatureSettingsService& service) : mService(service) {}

    void onFeatureSettingsReady() override { readySettings.push_back(readSettings(mService)); }
    void onScreenshotSettingsChanged(const model::ScreenshotFeatureSettings&) override {}
    void onRecordingSettingsChanged(const model::RecordingFeatureSettings&) override {}

    std::vector<Settings> readySettings;

private:
    const IFeatureSettingsService& mService;
};

struct SettingsRuntime
{
    const std::shared_ptr<ucf::framework::ICoreFramework> core = ucf::framework::createCoreFramework();
    const std::shared_ptr<IDataWarehouseService> warehouse = impl::createDataWarehouseService(core);
    const std::shared_ptr<IClientInfoService> clientInfo = impl::createClientInfoService(core);
    const std::shared_ptr<IAccountService> account = impl::createAccountService(core);
    const std::shared_ptr<IFeatureSettingsService> settings = impl::createFeatureSettingsService(core);

    SettingsRuntime()
    {
        core->initCoreFramework();
        core->registerService<IDataWarehouseService>(warehouse);
        core->registerService<IClientInfoService>(clientInfo);
        core->registerService<IAccountService>(account);
        core->registerService<IFeatureSettingsService>(settings);
        core->initServices();
    }

    ~SettingsRuntime() { core->exitCoreFramework(); }
};

} // namespace

TEST_CASE("FeatureSettingsService can be created through its public creator", "[FeatureSettingsService]")
{
    auto fakeCoreFramework = std::make_shared<ucf::framework::fakes::FakeCoreFramework>();
    REQUIRE(fakeCoreFramework != nullptr);

    auto service = ucf::service::impl::createFeatureSettingsService(fakeCoreFramework);
    REQUIRE(service != nullptr);
    REQUIRE(service->getServiceName() == "FeatureSettingsService");
}

TEST_CASE("FeatureSettingsService reloads isolated screenshot and recording settings", "[FeatureSettingsService][Integration]")
{
    using db::schema::RecordingSettingsTable;
    using db::schema::ScreenshotSettingsTable;

    const test::TemporaryDirectory storage;
    const test::ScopedStorageRoot storageRoot{storage.path};
    const SettingsRuntime runtime;
    const auto observer = std::make_shared<SettingsObserver>(*runtime.settings);
    runtime.settings->registerCallback(observer);
    runtime.clientInfo->initializeAppClient();
    REQUIRE(runtime.clientInfo->isClientInfoReady());
    CHECK(observer->readySettings.empty());
    checkSettings(readSettings(*runtime.settings), {});

    const Settings settingsA{
        {"screenshots-a", "jpg", 68, 4, false},
        {"recordings-a", "webm", 60, true, false, "mic-a", "system-a"}
    };
    const Settings settingsB{
        {"screenshots-b", "bmp", 82, 2, true},
        {"recordings-b", "mov", 15, false, true, "mic-b", "system-b"}
    };

    CHECK_FALSE(runtime.settings->updateScreenshotSettings(settingsA.screenshot));
    CHECK_FALSE(runtime.settings->updateRecordingSettings(settingsA.recording));

    REQUIRE(openAndWait(*runtime.account) == UserDataOpenResult::Opened);
    REQUIRE(runtime.account->currentSession());
    const auto userA = runtime.account->currentSession()->userDataId;
    const std::string userB = userA != "00000000-0000-4000-8000-000000000001"
        ? "00000000-0000-4000-8000-000000000001" : "00000000-0000-4000-8000-000000000002";
    REQUIRE(observer->readySettings.size() == 1);
    checkSettings(observer->readySettings.back(), {});
    REQUIRE(runtime.settings->updateScreenshotSettings(settingsA.screenshot));
    REQUIRE(runtime.settings->updateRecordingSettings(settingsA.recording));

    REQUIRE(runtime.account->closeUserSession() == UserSessionCloseResult::Closed);
    CHECK_FALSE(runtime.settings->updateScreenshotSettings(settingsB.screenshot));
    CHECK_FALSE(runtime.settings->updateRecordingSettings(settingsB.recording));
    checkSettings(readSettings(*runtime.settings), {});
    CHECK(observer->readySettings.size() == 1);

    REQUIRE(openSeededGuest(*runtime.account, *runtime.warehouse, *runtime.clientInfo, userB) == UserDataOpenResult::Opened);
    REQUIRE(observer->readySettings.size() == 2);
    checkSettings(observer->readySettings.back(), {});
    REQUIRE(runtime.settings->updateScreenshotSettings(settingsB.screenshot));
    REQUIRE(runtime.settings->updateRecordingSettings(settingsB.recording));
    checkSettings(readSettings(*runtime.settings), settingsB);
    REQUIRE(runtime.account->closeUserSession() == UserSessionCloseResult::Closed);

    REQUIRE(openSeededGuest(*runtime.account, *runtime.warehouse, *runtime.clientInfo, userA) == UserDataOpenResult::Opened);
    REQUIRE(observer->readySettings.size() == 3);
    checkSettings(observer->readySettings.back(), settingsA);

    const auto sessionA = runtime.account->currentSession();
    REQUIRE(sessionA);
    // Change each persisted row without touching the live settings to prove a fresh read.
    REQUIRE(runtime.warehouse->updateInDatabase(sessionA->dbId, ScreenshotSettingsTable::TableName,
        {ScreenshotSettingsTable::JpegQualityField}, {model::DatabaseDataValue{73}},
        {{ScreenshotSettingsTable::SettingsIdentifierField, "default", model::DBOperatorType::Equal}}) == 1);
    REQUIRE(runtime.warehouse->updateInDatabase(sessionA->dbId, RecordingSettingsTable::TableName,
        {RecordingSettingsTable::FramesPerSecondField}, {model::DatabaseDataValue{30}},
        {{RecordingSettingsTable::SettingsIdentifierField, "default", model::DBOperatorType::Equal}}) == 1);
    checkSettings(readSettings(*runtime.settings), settingsA);

    REQUIRE(runtime.account->closeUserSession() == UserSessionCloseResult::Closed);
    REQUIRE(openSeededGuest(*runtime.account, *runtime.warehouse, *runtime.clientInfo, userA) == UserDataOpenResult::Opened);
    REQUIRE(observer->readySettings.size() == 4);
    auto persistedA = settingsA;
    persistedA.screenshot.jpegQuality = 73;
    persistedA.recording.framesPerSecond = 30;
    checkSettings(observer->readySettings.back(), persistedA);

    REQUIRE(runtime.account->closeUserSession() == UserSessionCloseResult::Closed);
    REQUIRE(openSeededGuest(*runtime.account, *runtime.warehouse, *runtime.clientInfo, userB) == UserDataOpenResult::Opened);
    REQUIRE(observer->readySettings.size() == 5);
    checkSettings(observer->readySettings.back(), settingsB);
}
