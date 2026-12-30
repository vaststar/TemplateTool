#pragma once

#include <memory>
#include <vector>
#include <typeindex>

#include <ucf/utilities/NotificationHelper/NotificationHelper.h>
#include <ucf/CoreFramework/CoreFrameworkCallbackDefault.h>
#include <ucf/services/AccountService/IAccountServiceCallback.h>
#include <ucf/services/FeatureSettingsService/IFeatureSettingsService.h>
#include <ucf/services/FeatureSettingsService/FeatureSettingsServiceImplExport.h>

namespace ucf::service {

class FEATURE_SETTINGS_SERVICE_IMPL_API FeatureSettingsService final
    : public virtual IFeatureSettingsService
    , public virtual ucf::utilities::NotificationHelper<IFeatureSettingsServiceCallback>
    , public ucf::framework::CoreFrameworkCallbackDefault
    , public IAccountServiceCallback
    , public std::enable_shared_from_this<FeatureSettingsService>
{
public:
    explicit FeatureSettingsService(ucf::framework::ICoreFrameworkWPtr coreFramework);
    virtual ~FeatureSettingsService();
    FeatureSettingsService(const FeatureSettingsService&) = delete;
    FeatureSettingsService(FeatureSettingsService&&) = delete;
    FeatureSettingsService& operator=(const FeatureSettingsService&) = delete;
    FeatureSettingsService& operator=(FeatureSettingsService&&) = delete;

public:
    // IService
    virtual std::string getServiceName() const override;
    virtual std::vector<ServiceDependency> dependencies() const override;

    // ICoreFrameworkCallback
    virtual void onServiceInitialized() override;
    virtual void onCoreFrameworkExit() override;

    // IFeatureSettingsService
    virtual model::ScreenshotFeatureSettings getScreenshotSettings() const override;
    virtual bool updateScreenshotSettings(const model::ScreenshotFeatureSettings& screenshotSettings) override;
    virtual model::RecordingFeatureSettings getRecordingSettings() const override;
    virtual bool updateRecordingSettings(const model::RecordingFeatureSettings& recordingSettings) override;

protected:
    // IService
    virtual void initService() override;
    virtual void deinitService() override;

private:
    void onAccountSessionStarted(const AccountSession& session) override;
    void onAccountSessionEnded(const AccountSession& session, AccountSessionEndReason reason) override;
    void onAccountSessionSwitched(const AccountSession& previous, const AccountSession& current) override;
    void releaseSession(const AccountSession& session);

    class DataPrivate;
    std::unique_ptr<DataPrivate> mDataPrivate;
};

} // namespace ucf::service
