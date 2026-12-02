#pragma once

#include <cstddef>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include <ucf/services/AccountService/AccountTypes.h>
#include <ucf/utilities/SinkNotifier/SinkNotifier.h>

#include "CameraDirectoryEntities.h"
#include "CameraDirectoryNotificationSink.h"

namespace ucf::framework {
    class ICoreFramework;
    using ICoreFrameworkWPtr = std::weak_ptr<ICoreFramework>;
}

namespace ucf::service {

class CameraDirectoryModel;

class CameraDirectoryManager final
    : public ucf::utilities::SinkNotifier<ICameraDirectoryNotificationSink>
    , public std::enable_shared_from_this<CameraDirectoryManager>
{
public:
    explicit CameraDirectoryManager(ucf::framework::ICoreFrameworkWPtr coreFramework);
    ~CameraDirectoryManager();
    CameraDirectoryManager(const CameraDirectoryManager&) = delete;
    CameraDirectoryManager(CameraDirectoryManager&&) = delete;
    CameraDirectoryManager& operator=(const CameraDirectoryManager&) = delete;
    CameraDirectoryManager& operator=(CameraDirectoryManager&&) = delete;

public:
    // ===== Read =====
    model::CameraGroupArray             getCameraGroups() const;
    model::CameraEntryArray             getCameras() const;
    model::CameraDirectoryRelationArray getCameraRelations() const;
    model::ICameraGroupPtr              getCameraGroup(const std::string& nodeId) const;
    model::ICameraEntryPtr              getCamera(const std::string& nodeId) const;

    // ===== Batch write =====
    model::CameraGroupArray addCameraGroups(const model::CameraGroupArray& groups);
    model::CameraGroupArray updateCameraGroups(const model::CameraGroupArray& groups);
    std::vector<std::string> removeCameraGroups(const std::vector<std::string>& nodeIds);

    model::CameraEntryArray addCameras(const model::CameraEntryArray& cameras);
    model::CameraEntryArray updateCameras(const model::CameraEntryArray& cameras);
    std::vector<std::string> removeCameras(const std::vector<std::string>& nodeIds);

    model::CameraDirectoryRelationArray addCameraRelations(const model::CameraDirectoryRelationArray& relations);
    model::CameraDirectoryRelationArray updateCameraRelations(const model::CameraDirectoryRelationArray& relations);
    std::vector<std::string>            removeCameraRelations(const std::vector<std::string>& relationIds);

    // ===== Lifecycle =====
    enum class Subscription { Legacy, Account, Inactive };

    void setSubscription(Subscription subscription);
    Subscription deactivate();
    void bindLegacyDatabase(const std::string& dbId);
    void onUserSessionReady(const UserSession& session);
    void onUserSessionEnded(const UserSession& session);
    void loadCameraDirectory();
    bool isCameraDirectoryReady() const;

private:
    enum class LoadStage { Uninit, DbBound, Loading, Ready };

    std::string legacyDatabaseId() const;
    std::optional<UserSession> accountSession() const;
    std::optional<UserSession> selectedDirectoryLocked() const;
    bool isSelected(const UserSession& session) const;
    void clearDirectoryLocked();

    template <typename Method, typename... Args>
    auto readDirectory(Method method, const Args&... args) const;

    template <typename Method, typename Notification, typename Arg>
    auto writeDirectory(Method method, Notification notification, const Arg& arg);

    const ucf::framework::ICoreFrameworkWPtr mCoreFrameworkWPtr;
    const std::unique_ptr<CameraDirectoryModel> mCameraDirectoryModel;
    mutable std::mutex mMutex;
    Subscription mSubscription = Subscription::Legacy;
    LoadStage mLoadStage = LoadStage::Uninit;
    std::optional<UserSession> mSession;
    std::string mLegacyDbId;
    bool mLegacyLoadPending = false;
    std::size_t mLoadAttempt = 0;
};

} // namespace ucf::service
