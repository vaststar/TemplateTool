#include "CameraDirectoryManager.h"

#include <type_traits>
#include <utility>

#include <ucf/CoreFramework/ICoreFramework.h>
#include <ucf/services/AccountService/IAccountService.h>
#include <ucf/services/ClientInfoService/IClientInfoService.h>
#include <ucf/services/DataWarehouseService/DatabaseConfig.h>

#include "CameraDirectoryModel.h"
#include "CameraDirectoryServiceLogger.h"

namespace ucf::service {
namespace {

bool sameSession(const UserSession& left, const UserSession& right)
{
    return left.sessionId == right.sessionId && left.userId == right.userId && left.dbId == right.dbId;
}

} // namespace

CameraDirectoryManager::CameraDirectoryManager(ucf::framework::ICoreFrameworkWPtr coreFramework)
    : mCoreFrameworkWPtr(coreFramework)
    , mCameraDirectoryModel(std::make_unique<CameraDirectoryModel>(coreFramework))
{
    SERVICE_LOG_DEBUG("CameraDirectoryManager constructed, address: " << this);
}

CameraDirectoryManager::~CameraDirectoryManager()
{
    SERVICE_LOG_DEBUG("CameraDirectoryManager destroying, address: " << this);
}

template <typename Method, typename... Args>
auto CameraDirectoryManager::readDirectory(Method method, const Args&... args) const
{
    using Result = std::invoke_result_t<Method, const CameraDirectoryModel&, const std::string&, const Args&...>;
    std::scoped_lock lock(mMutex);
    if (const auto directory = selectedDirectoryLocked())
    {
        return ((*mCameraDirectoryModel).*method)(directory->userId, args...);
    }
    return Result{};
}

template <typename Method, typename Notification, typename Arg>
auto CameraDirectoryManager::writeDirectory(Method method, Notification notification, const Arg& arg)
{
    using Result = std::invoke_result_t<Method, CameraDirectoryModel&, const std::string&, const std::string&, const Arg&>;
    UserSession session;
    Result accepted;
    {
        // Keep the selected directory pinned through the synchronous database calls.
        std::scoped_lock lock(mMutex);
        const auto directory = selectedDirectoryLocked();
        if (!directory)
        {
            return accepted;
        }
        session = *directory;
        const auto dbId = mSubscription == Subscription::Legacy && session.dbId.empty()
            ? legacyDatabaseId() : session.dbId;
        accepted = ((*mCameraDirectoryModel).*method)(session.userId, dbId, arg);
    }
    if (!accepted.empty() && isSelected(session))
    {
        notifySink(notification, accepted, CameraDirectoryNotificationSource::Local);
    }
    return accepted;
}

// ===== Read =====

model::CameraGroupArray CameraDirectoryManager::getCameraGroups() const
{
    return readDirectory(&CameraDirectoryModel::getCameraGroups);
}

model::CameraEntryArray CameraDirectoryManager::getCameras() const
{
    return readDirectory(&CameraDirectoryModel::getCameras);
}

model::CameraDirectoryRelationArray CameraDirectoryManager::getCameraRelations() const
{
    return readDirectory(&CameraDirectoryModel::getCameraRelations);
}

model::ICameraGroupPtr CameraDirectoryManager::getCameraGroup(const std::string& nodeId) const
{
    return readDirectory(&CameraDirectoryModel::getCameraGroup, nodeId);
}

model::ICameraEntryPtr CameraDirectoryManager::getCamera(const std::string& nodeId) const
{
    return readDirectory(&CameraDirectoryModel::getCamera, nodeId);
}

// ===== Group writes =====

model::CameraGroupArray CameraDirectoryManager::addCameraGroups(const model::CameraGroupArray& groups)
{
    return writeDirectory(&CameraDirectoryModel::addCameraGroups, &ICameraDirectoryNotificationSink::onGroupsAdded, groups);
}

model::CameraGroupArray CameraDirectoryManager::updateCameraGroups(const model::CameraGroupArray& groups)
{
    return writeDirectory(&CameraDirectoryModel::updateCameraGroups, &ICameraDirectoryNotificationSink::onGroupsUpdated, groups);
}

std::vector<std::string> CameraDirectoryManager::removeCameraGroups(const std::vector<std::string>& nodeIds)
{
    return writeDirectory(&CameraDirectoryModel::removeCameraGroups, &ICameraDirectoryNotificationSink::onGroupsRemoved, nodeIds);
}

// ===== Camera writes =====

model::CameraEntryArray CameraDirectoryManager::addCameras(const model::CameraEntryArray& cameras)
{
    return writeDirectory(&CameraDirectoryModel::addCameras, &ICameraDirectoryNotificationSink::onCamerasAdded, cameras);
}

model::CameraEntryArray CameraDirectoryManager::updateCameras(const model::CameraEntryArray& cameras)
{
    return writeDirectory(&CameraDirectoryModel::updateCameras, &ICameraDirectoryNotificationSink::onCamerasUpdated, cameras);
}

std::vector<std::string> CameraDirectoryManager::removeCameras(const std::vector<std::string>& nodeIds)
{
    return writeDirectory(&CameraDirectoryModel::removeCameras, &ICameraDirectoryNotificationSink::onCamerasRemoved, nodeIds);
}

// ===== Relation writes =====

model::CameraDirectoryRelationArray CameraDirectoryManager::addCameraRelations(const model::CameraDirectoryRelationArray& relations)
{
    return writeDirectory(&CameraDirectoryModel::addCameraRelations, &ICameraDirectoryNotificationSink::onRelationsAdded, relations);
}

model::CameraDirectoryRelationArray CameraDirectoryManager::updateCameraRelations(const model::CameraDirectoryRelationArray& relations)
{
    return writeDirectory(&CameraDirectoryModel::updateCameraRelations, &ICameraDirectoryNotificationSink::onRelationsUpdated, relations);
}

std::vector<std::string> CameraDirectoryManager::removeCameraRelations(const std::vector<std::string>& relationIds)
{
    return writeDirectory(&CameraDirectoryModel::removeCameraRelations, &ICameraDirectoryNotificationSink::onRelationsRemoved, relationIds);
}

// ===== Lifecycle =====

void CameraDirectoryManager::setSubscription(Subscription subscription)
{
    std::scoped_lock lock(mMutex);
    if (mSubscription != subscription)
    {
        clearDirectoryLocked();
        mSubscription = subscription;
    }
}

CameraDirectoryManager::Subscription CameraDirectoryManager::deactivate()
{
    std::scoped_lock lock(mMutex);
    clearDirectoryLocked();
    return std::exchange(mSubscription, Subscription::Inactive);
}

void CameraDirectoryManager::clearDirectoryLocked()
{
    mCameraDirectoryModel->eraseDirectory(mSession ? mSession->userId : std::string{});
    mSession.reset();
    mLegacyDbId.clear();
    mLegacyLoadPending = false;
    mLoadStage = LoadStage::Uninit;
}

std::string CameraDirectoryManager::legacyDatabaseId() const
{
    const auto core = mCoreFrameworkWPtr.lock();
    const auto clientInfo = core ? core->getService<IClientInfoService>().lock() : nullptr;
    return clientInfo ? clientInfo->getSharedDBConfig().getDBId() : std::string{};
}

std::optional<UserSession> CameraDirectoryManager::accountSession() const
{
    const auto core = mCoreFrameworkWPtr.lock();
    const auto account = core ? core->getService<IAccountService>().lock() : nullptr;
    return account ? account->currentSession() : std::nullopt;
}

std::optional<UserSession> CameraDirectoryManager::selectedDirectoryLocked() const
{
    if (mSubscription == Subscription::Legacy)
    {
        return UserSession{{}, {}, mLegacyDbId};
    }
    if (mSubscription == Subscription::Account && mSession)
    {
        const auto current = accountSession();
        if (current && sameSession(*current, *mSession))
        {
            return current;
        }
    }
    return std::nullopt;
}

bool CameraDirectoryManager::isSelected(const UserSession& session) const
{
    std::scoped_lock lock(mMutex);
    const auto selected = selectedDirectoryLocked();
    return selected && sameSession(*selected, session);
}

void CameraDirectoryManager::bindLegacyDatabase(const std::string& dbId)
{
    bool loadPending;
    {
        std::scoped_lock lock(mMutex);
        if (mSubscription != Subscription::Legacy || mLoadStage != LoadStage::Uninit ||
            dbId.empty() || dbId != legacyDatabaseId())
        {
            return;
        }
        mLegacyDbId = dbId;
        mLoadStage = LoadStage::DbBound;
        loadPending = std::exchange(mLegacyLoadPending, false);
    }
    if (loadPending)
    {
        loadCameraDirectory();
    }
}

void CameraDirectoryManager::onUserSessionReady(const UserSession& session)
{
    {
        std::scoped_lock lock(mMutex);
        if (mSubscription != Subscription::Account || mSession ||
            session.userId.empty() || session.sessionId.empty() || session.dbId.empty())
        {
            return;
        }
        const auto current = accountSession();
        if (!current || !sameSession(*current, session))
        {
            return;
        }
        mSession = current;
        mLoadStage = LoadStage::DbBound;
    }
    loadCameraDirectory();
}

void CameraDirectoryManager::onUserSessionEnded(const UserSession& session)
{
    {
        std::scoped_lock lock(mMutex);
        if (!mSession || !sameSession(*mSession, session))
        {
            return;
        }
        clearDirectoryLocked();
    }
    notifySink(&ICameraDirectoryNotificationSink::onDirectoryInvalidated);
}

void CameraDirectoryManager::loadCameraDirectory()
{
    std::optional<UserSession> directory;
    std::size_t loadAttempt;
    {
        std::scoped_lock lock(mMutex);
        if (mSubscription == Subscription::Legacy && mLoadStage == LoadStage::Uninit)
        {
            mLegacyLoadPending = true;
        }
        if (mLoadStage != LoadStage::DbBound || !(directory = selectedDirectoryLocked()))
        {
            return;
        }
        mLoadStage = LoadStage::Loading;
        loadAttempt = ++mLoadAttempt;
    }

    mCameraDirectoryModel->loadCameraDirectory(directory->dbId,
        [weakSelf = weak_from_this(), directory = *directory, loadAttempt](const CameraDirectoryModel::LoadedDirectory& loaded)
        {
            if (const auto self = weakSelf.lock())
            {
                {
                    std::scoped_lock lock(self->mMutex);
                    const auto current = self->selectedDirectoryLocked();
                    if (!current || !sameSession(*current, directory) ||
                        self->mLoadStage != LoadStage::Loading || self->mLoadAttempt != loadAttempt)
                    {
                        return;
                    }
                    self->mCameraDirectoryModel->mergeLoadedDirectory(directory.userId, loaded);
                    self->mLoadStage = LoadStage::Ready;
                }
                if (self->isSelected(directory))
                {
                    self->notifySink(&ICameraDirectoryNotificationSink::onDirectoryLoaded);
                }
            }
        });
}

bool CameraDirectoryManager::isCameraDirectoryReady() const
{
    std::scoped_lock lock(mMutex);
    return mLoadStage == LoadStage::Ready && selectedDirectoryLocked().has_value();
}

} // namespace ucf::service
