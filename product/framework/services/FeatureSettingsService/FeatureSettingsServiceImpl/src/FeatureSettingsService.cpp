#include "FeatureSettingsService.h"

#include <ucf/CoreFramework/ICoreFramework.h>
#include <ucf/services/AccountService/IAccountService.h>
#include <ucf/services/FeatureSettingsService/FeatureSettingsServiceCreator.h>
#include <ucf/services/DataWarehouseService/IDataWarehouseService.h>

#include "FeatureSettingsManager.h"
#include "FeatureSettingsServiceLogger.h"

namespace ucf::service {

/////////////////////////////////////////////////////////////////////////////////////
////////////////////Start DataPrivate Logic///////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////

class FeatureSettingsService::DataPrivate {
public:
    explicit DataPrivate(ucf::framework::ICoreFrameworkWPtr coreFramework);
    ucf::framework::ICoreFrameworkWPtr getCoreFramework() const;
    FeatureSettingsManager& getFeatureSettingsManager();
    const FeatureSettingsManager& getFeatureSettingsManager() const;
private:
    ucf::framework::ICoreFrameworkWPtr mCoreFrameworkWPtr;
    std::shared_ptr<FeatureSettingsManager> mFeatureSettingsManager;
};

FeatureSettingsService::DataPrivate::DataPrivate(ucf::framework::ICoreFrameworkWPtr coreFramework)
    : mCoreFrameworkWPtr(coreFramework)
    , mFeatureSettingsManager(std::make_shared<FeatureSettingsManager>(coreFramework))
{
}

ucf::framework::ICoreFrameworkWPtr FeatureSettingsService::DataPrivate::getCoreFramework() const
{
    return mCoreFrameworkWPtr;
}

FeatureSettingsManager& FeatureSettingsService::DataPrivate::getFeatureSettingsManager()
{
    return *mFeatureSettingsManager;
}

const FeatureSettingsManager& FeatureSettingsService::DataPrivate::getFeatureSettingsManager() const
{
    return *mFeatureSettingsManager;
}

/////////////////////////////////////////////////////////////////////////////////////
////////////////////Finish DataPrivate Logic//////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////

/////////////////////////////////////////////////////////////////////////////////////
////////////////////Start FeatureSettingsService Logic////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////

namespace impl {
std::shared_ptr<IFeatureSettingsService> createFeatureSettingsService(ucf::framework::ICoreFrameworkWPtr coreFramework)
{
    return std::make_shared<FeatureSettingsService>(coreFramework);
}
} // namespace impl

FeatureSettingsService::FeatureSettingsService(ucf::framework::ICoreFrameworkWPtr coreFramework)
    : mDataPrivate(std::make_unique<DataPrivate>(coreFramework))
{
    SERVICE_LOG_DEBUG("FeatureSettingsService constructed, address: " << this);
}

FeatureSettingsService::~FeatureSettingsService()
{
    SERVICE_LOG_DEBUG("FeatureSettingsService destroying, address: " << this);
}

void FeatureSettingsService::initService()
{
    if (const auto coreFramework = mDataPrivate->getCoreFramework().lock())
    {
        const auto self = shared_from_this();
        coreFramework->registerCallback(self);
        if (const auto account = coreFramework->getService<IAccountService>().lock())
        {
            mDataPrivate->getFeatureSettingsManager().activate();
            account->registerCallback(self);
            if (const auto session = account->currentSession())
            {
                onUserSessionOpened(*session);
            }
        }
    }
}

void FeatureSettingsService::deinitService()
{
    mDataPrivate->getFeatureSettingsManager().deactivate();
    if (const auto coreFramework = mDataPrivate->getCoreFramework().lock())
    {
        const auto self = shared_from_this();
        coreFramework->unRegisterCallback(self);
        if (const auto account = coreFramework->getService<IAccountService>().lock())
        {
            account->unRegisterCallback(self);
        }
    }
}

std::string FeatureSettingsService::getServiceName() const
{
    return "FeatureSettingsService";
}

std::vector<ServiceDependency> FeatureSettingsService::dependencies() const
{
    return {
        { std::type_index(typeid(IDataWarehouseService)), DependencyKind::Required },
        { std::type_index(typeid(IAccountService)), DependencyKind::Required }
    };
}

void FeatureSettingsService::onServiceInitialized()
{
    SERVICE_LOG_DEBUG("FeatureSettingsService initialized");
}

void FeatureSettingsService::onCoreFrameworkExit()
{
    SERVICE_LOG_DEBUG("CoreFramework exit notification received");
}

void FeatureSettingsService::onAccountSessionChanged(const std::optional<AccountSession>& previous,
                                      const std::optional<AccountSession>& current, AccountSessionChange)
{
    if (previous)
    {
        onUserSessionClosed(*previous);
    }
    if (current)
    {
        onUserSessionOpened(*current);
    }
}

void FeatureSettingsService::onUserSessionOpened(const AccountSession& session)
{
    mDataPrivate->getFeatureSettingsManager().onUserSessionOpened(session, [weakSelf = weak_from_this()] {
        if (const auto self = weakSelf.lock())
        {
            self->fireNotification(&IFeatureSettingsServiceCallback::onFeatureSettingsReady);
        }
    });
}

void FeatureSettingsService::onUserSessionClosed(const AccountSession& session)
{
    mDataPrivate->getFeatureSettingsManager().onUserSessionClosed(session);
}

model::ScreenshotFeatureSettings FeatureSettingsService::getScreenshotSettings() const
{
    return mDataPrivate->getFeatureSettingsManager().getScreenshotSettings();
}

bool FeatureSettingsService::updateScreenshotSettings(const model::ScreenshotFeatureSettings& screenshotSettings)
{
    return mDataPrivate->getFeatureSettingsManager().updateScreenshotSettings(screenshotSettings, [this, &screenshotSettings] {
        fireNotification(&IFeatureSettingsServiceCallback::onScreenshotSettingsChanged, screenshotSettings);
    });
}

model::RecordingFeatureSettings FeatureSettingsService::getRecordingSettings() const
{
    return mDataPrivate->getFeatureSettingsManager().getRecordingSettings();
}

bool FeatureSettingsService::updateRecordingSettings(const model::RecordingFeatureSettings& recordingSettings)
{
    return mDataPrivate->getFeatureSettingsManager().updateRecordingSettings(recordingSettings, [this, &recordingSettings] {
        fireNotification(&IFeatureSettingsServiceCallback::onRecordingSettingsChanged, recordingSettings);
    });
}

/////////////////////////////////////////////////////////////////////////////////////
////////////////////Finish FeatureSettingsService Logic///////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////

} // namespace ucf::service
