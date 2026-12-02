#include "CameraDirectoryService.h"

#include <ucf/CoreFramework/ICoreFramework.h>
#include <ucf/services/AccountService/IAccountService.h>
#include <ucf/services/CameraDirectoryService/CameraDirectoryServiceCreator.h>
#include <ucf/services/DataWarehouseService/IDataWarehouseService.h>
#include <ucf/services/MediaService/IMediaService.h>
#include <ucf/services/ClientInfoService/IClientInfoService.h>

#include "CameraDirectoryManager.h"
#include "CameraDirectoryServiceLogger.h"

namespace ucf::service {

/////////////////////////////////////////////////////////////////////////////////////
////////////////////Start DataPrivate Logic///////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////

class CameraDirectoryService::DataPrivate
{
public:
    explicit DataPrivate(ucf::framework::ICoreFrameworkWPtr coreFramework);
    ucf::framework::ICoreFrameworkWPtr getCoreFramework() const;
    CameraDirectoryManager& getManager();
    const CameraDirectoryManager& getManager() const;

private:
    ucf::framework::ICoreFrameworkWPtr mCoreFrameworkWPtr;
    std::shared_ptr<CameraDirectoryManager> mManager;
};

CameraDirectoryService::DataPrivate::DataPrivate(ucf::framework::ICoreFrameworkWPtr coreFramework)
    : mCoreFrameworkWPtr(coreFramework)
    , mManager(std::make_shared<CameraDirectoryManager>(coreFramework))
{
}

ucf::framework::ICoreFrameworkWPtr CameraDirectoryService::DataPrivate::getCoreFramework() const
{
    return mCoreFrameworkWPtr;
}

CameraDirectoryManager& CameraDirectoryService::DataPrivate::getManager()
{
    return *mManager;
}

const CameraDirectoryManager& CameraDirectoryService::DataPrivate::getManager() const
{
    return *mManager;
}

/////////////////////////////////////////////////////////////////////////////////////
////////////////////Finish DataPrivate Logic//////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////

/////////////////////////////////////////////////////////////////////////////////////
////////////////////Start CameraDirectoryService Logic////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////

namespace impl {
std::shared_ptr<ICameraDirectoryService> createCameraDirectoryService(ucf::framework::ICoreFrameworkWPtr coreFramework)
{
    return std::make_shared<CameraDirectoryService>(coreFramework);
}
} // namespace impl

CameraDirectoryService::CameraDirectoryService(ucf::framework::ICoreFrameworkWPtr coreFramework)
    : mDataPrivate(std::make_unique<DataPrivate>(coreFramework))
{
    SERVICE_LOG_DEBUG("CameraDirectoryService constructed, address: " << this);
}

CameraDirectoryService::~CameraDirectoryService()
{
    SERVICE_LOG_DEBUG("CameraDirectoryService destroying, address: " << this);
}

void CameraDirectoryService::initService()
{
    // Inject the sink first: must happen before registering any external callback that
    // could trigger a change, otherwise an early callback would arrive before the sink
    // is in place and events would be lost.
    auto self = shared_from_this();
    mDataPrivate->getManager().setNotificationSink(
        std::static_pointer_cast<ICameraDirectoryNotificationSink>(self));

    if (auto coreFramework = mDataPrivate->getCoreFramework().lock())
    {
        coreFramework->registerCallback(self);
        if (auto accountService = coreFramework->getService<IAccountService>().lock())
        {
            mDataPrivate->getManager().setSubscription(CameraDirectoryManager::Subscription::Account);
            accountService->registerCallback(self);
            if (const auto session = accountService->currentSession())
            {
                onUserSessionReady(*session);
            }
        }
        else
        {
            mDataPrivate->getManager().setSubscription(CameraDirectoryManager::Subscription::Legacy);
            if (auto dataWarehouseService = coreFramework->getService<IDataWarehouseService>().lock())
            {
                dataWarehouseService->registerCallback(self);
            }
        }
    }
}

void CameraDirectoryService::deinitService()
{
    const auto subscription = mDataPrivate->getManager().deactivate();
    const auto self = shared_from_this();
    if (const auto coreFramework = mDataPrivate->getCoreFramework().lock())
    {
        coreFramework->unRegisterCallback(self);
        if (subscription == CameraDirectoryManager::Subscription::Account)
        {
            if (const auto account = coreFramework->getService<IAccountService>().lock())
            {
                account->unRegisterCallback(self);
            }
        }
        else if (subscription == CameraDirectoryManager::Subscription::Legacy)
        {
            if (const auto warehouse = coreFramework->getService<IDataWarehouseService>().lock())
            {
                warehouse->unRegisterCallback(self);
            }
        }
    }
}

std::string CameraDirectoryService::getServiceName() const
{
    return "CameraDirectoryService";
}

std::vector<ServiceDependency> CameraDirectoryService::dependencies() const
{
    return {
        { std::type_index(typeid(IMediaService)), DependencyKind::Required },
        { std::type_index(typeid(IDataWarehouseService)), DependencyKind::Required },
        { std::type_index(typeid(IClientInfoService)), DependencyKind::Required },
        { std::type_index(typeid(IAccountService)), DependencyKind::Optional }
    };
}

void CameraDirectoryService::onServiceInitialized()
{
    SERVICE_LOG_DEBUG("CameraDirectoryService initialized");
}

void CameraDirectoryService::onCoreFrameworkExit()
{
    SERVICE_LOG_DEBUG("CoreFramework exit notification received");
}

void CameraDirectoryService::OnDatabaseInitialized(const std::string& dbId)
{
    mDataPrivate->getManager().bindLegacyDatabase(dbId);
}

void CameraDirectoryService::onUserSessionReady(const UserSession& session)
{
    mDataPrivate->getManager().onUserSessionReady(session);
}

void CameraDirectoryService::onUserSessionEnded(const UserSession& session)
{
    mDataPrivate->getManager().onUserSessionEnded(session);
}

// ===== Read =====
model::CameraGroupArray CameraDirectoryService::getCameraGroups() const
{
    return mDataPrivate->getManager().getCameraGroups();
}

model::CameraEntryArray CameraDirectoryService::getCameras() const
{
    return mDataPrivate->getManager().getCameras();
}

model::CameraDirectoryRelationArray CameraDirectoryService::getCameraRelations() const
{
    return mDataPrivate->getManager().getCameraRelations();
}

model::ICameraGroupPtr CameraDirectoryService::getCameraGroup(const std::string& nodeId) const
{
    return mDataPrivate->getManager().getCameraGroup(nodeId);
}

model::ICameraEntryPtr CameraDirectoryService::getCamera(const std::string& nodeId) const
{
    return mDataPrivate->getManager().getCamera(nodeId);
}

// ===== Batch write =====
void CameraDirectoryService::addCameraGroups(const model::CameraGroupArray& groups)
{
    mDataPrivate->getManager().addCameraGroups(groups);
}

void CameraDirectoryService::updateCameraGroups(const model::CameraGroupArray& groups)
{
    mDataPrivate->getManager().updateCameraGroups(groups);
}

void CameraDirectoryService::removeCameraGroups(const std::vector<std::string>& nodeIds)
{
    mDataPrivate->getManager().removeCameraGroups(nodeIds);
}

void CameraDirectoryService::addCameras(const model::CameraEntryArray& cameras)
{
    mDataPrivate->getManager().addCameras(cameras);
}

void CameraDirectoryService::updateCameras(const model::CameraEntryArray& cameras)
{
    mDataPrivate->getManager().updateCameras(cameras);
}

void CameraDirectoryService::removeCameras(const std::vector<std::string>& nodeIds)
{
    mDataPrivate->getManager().removeCameras(nodeIds);
}

void CameraDirectoryService::addCameraRelations(const model::CameraDirectoryRelationArray& relations)
{
    mDataPrivate->getManager().addCameraRelations(relations);
}

void CameraDirectoryService::updateCameraRelations(const model::CameraDirectoryRelationArray& relations)
{
    mDataPrivate->getManager().updateCameraRelations(relations);
}

void CameraDirectoryService::removeCameraRelations(const std::vector<std::string>& relationIds)
{
    mDataPrivate->getManager().removeCameraRelations(relationIds);
}

// ===== Lifecycle =====
void CameraDirectoryService::loadCameraDirectory()
{
    mDataPrivate->getManager().loadCameraDirectory();
}

bool CameraDirectoryService::isCameraDirectoryReady() const
{
    return mDataPrivate->getManager().isCameraDirectoryReady();
}

// ===== ICameraDirectoryNotificationSink =====
void CameraDirectoryService::onGroupsAdded(const model::CameraGroupArray& groups, CameraDirectoryNotificationSource /*src*/)
{
    fireNotification(&ICameraDirectoryServiceCallback::onCameraGroupsAdded, groups);
}

void CameraDirectoryService::onGroupsUpdated(const model::CameraGroupArray& groups, CameraDirectoryNotificationSource /*src*/)
{
    fireNotification(&ICameraDirectoryServiceCallback::onCameraGroupsUpdated, groups);
}

void CameraDirectoryService::onGroupsRemoved(const std::vector<std::string>& nodeIds, CameraDirectoryNotificationSource /*src*/)
{
    fireNotification(&ICameraDirectoryServiceCallback::onCameraGroupsRemoved, nodeIds);
}

void CameraDirectoryService::onCamerasAdded(const model::CameraEntryArray& cameras, CameraDirectoryNotificationSource /*src*/)
{
    fireNotification(&ICameraDirectoryServiceCallback::onCamerasAdded, cameras);
}

void CameraDirectoryService::onCamerasUpdated(const model::CameraEntryArray& cameras, CameraDirectoryNotificationSource /*src*/)
{
    fireNotification(&ICameraDirectoryServiceCallback::onCamerasUpdated, cameras);
}

void CameraDirectoryService::onCamerasRemoved(const std::vector<std::string>& nodeIds, CameraDirectoryNotificationSource /*src*/)
{
    fireNotification(&ICameraDirectoryServiceCallback::onCamerasRemoved, nodeIds);
}

void CameraDirectoryService::onRelationsAdded(const model::CameraDirectoryRelationArray& relations, CameraDirectoryNotificationSource /*src*/)
{
    fireNotification(&ICameraDirectoryServiceCallback::onCameraRelationsAdded, relations);
}

void CameraDirectoryService::onRelationsUpdated(const model::CameraDirectoryRelationArray& relations, CameraDirectoryNotificationSource /*src*/)
{
    fireNotification(&ICameraDirectoryServiceCallback::onCameraRelationsUpdated, relations);
}

void CameraDirectoryService::onRelationsRemoved(const std::vector<std::string>& relationIds, CameraDirectoryNotificationSource /*src*/)
{
    fireNotification(&ICameraDirectoryServiceCallback::onCameraRelationsRemoved, relationIds);
}

void CameraDirectoryService::onDirectoryInvalidated()
{
    fireNotification(&ICameraDirectoryServiceCallback::onCameraDirectoryInvalidated);
}

void CameraDirectoryService::onDirectoryLoaded()
{
    fireNotification(&ICameraDirectoryServiceCallback::onCameraDirectoryReady);
}

void CameraDirectoryService::onDirectoryLoadFailed(CameraDirectoryLoadError error)
{
    fireNotification(&ICameraDirectoryServiceCallback::onCameraDirectoryLoadFailed, error);
}

/////////////////////////////////////////////////////////////////////////////////////
////////////////////Finish CameraDirectoryService Logic///////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////

} // namespace ucf::service
