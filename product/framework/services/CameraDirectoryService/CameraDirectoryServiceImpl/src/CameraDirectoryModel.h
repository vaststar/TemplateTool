#pragma once

#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

#include "CameraDirectoryEntities.h"

namespace ucf::framework {
    class ICoreFramework;
    using ICoreFrameworkWPtr = std::weak_ptr<ICoreFramework>;
}

namespace ucf::service {

class CameraDirectoryDBAccess;

// Coordinates the in-memory view with database persistence:
//   - In-memory layer: batched CRUD protected by a mutex.
//   - Persistence layer: owns CameraDirectoryDBAccess and flushes accepted writes to disk.
class CameraDirectoryModel
{
public:
    explicit CameraDirectoryModel(ucf::framework::ICoreFrameworkWPtr coreFramework);
    ~CameraDirectoryModel();
    CameraDirectoryModel(const CameraDirectoryModel&) = delete;
    CameraDirectoryModel(CameraDirectoryModel&&) = delete;
    CameraDirectoryModel& operator=(const CameraDirectoryModel&) = delete;
    CameraDirectoryModel& operator=(CameraDirectoryModel&&) = delete;

public:
    // ===== Read =====
    model::CameraGroupArray             getCameraGroups(const std::string& userId) const;
    model::CameraEntryArray             getCameras(const std::string& userId) const;
    model::CameraDirectoryRelationArray getCameraRelations(const std::string& userId) const;
    model::ICameraGroupPtr              getCameraGroup(const std::string& userId, const std::string& nodeId) const;
    model::ICameraEntryPtr              getCamera(const std::string& userId, const std::string& nodeId) const;

    // ===== Batch write: memory first then DB; returns items that actually took effect =====
    model::CameraGroupArray addCameraGroups(const std::string& userId, const std::string& dbId, const model::CameraGroupArray& groups);
    model::CameraGroupArray updateCameraGroups(const std::string& userId, const std::string& dbId, const model::CameraGroupArray& groups);
    std::vector<std::string> removeCameraGroups(const std::string& userId, const std::string& dbId, const std::vector<std::string>& nodeIds);

    model::CameraEntryArray addCameras(const std::string& userId, const std::string& dbId, const model::CameraEntryArray& cameras);
    model::CameraEntryArray updateCameras(const std::string& userId, const std::string& dbId, const model::CameraEntryArray& cameras);
    std::vector<std::string> removeCameras(const std::string& userId, const std::string& dbId, const std::vector<std::string>& nodeIds);

    model::CameraDirectoryRelationArray addCameraRelations(const std::string& userId, const std::string& dbId, const model::CameraDirectoryRelationArray& relations);
    model::CameraDirectoryRelationArray updateCameraRelations(const std::string& userId, const std::string& dbId, const model::CameraDirectoryRelationArray& relations);
    std::vector<std::string>            removeCameraRelations(const std::string& userId, const std::string& dbId, const std::vector<std::string>& relationIds);

    struct LoadedDirectory
    {
        model::CameraGroupArray groups;
        model::CameraEntryArray cameras;
        model::CameraDirectoryRelationArray relations;
    };

    using LoadCallback = std::function<void(const LoadedDirectory&)>;
    void loadCameraDirectory(const std::string& dbId, LoadCallback callback) const;
    void mergeLoadedDirectory(const std::string& userId, const LoadedDirectory& loaded);
    void eraseDirectory(const std::string& userId);

private:
    struct DirectoryState
    {
        std::unordered_map<std::string, std::shared_ptr<model::CameraGroupImpl>> groups;
        std::unordered_map<std::string, std::shared_ptr<model::CameraEntryImpl>> cameras;
        std::unordered_map<std::string, std::shared_ptr<model::CameraDirectoryRelationImpl>> relations;
    };

    static model::CameraGroupArray addCameraGroupsInMemory(DirectoryState& directory, const model::CameraGroupArray& groups);
    static model::CameraGroupArray updateCameraGroupsInMemory(DirectoryState& directory, const model::CameraGroupArray& groups);
    static std::vector<std::string> removeCameraGroupsInMemory(DirectoryState& directory, const std::vector<std::string>& nodeIds);
    static model::CameraEntryArray addCamerasInMemory(DirectoryState& directory, const model::CameraEntryArray& cameras);
    static model::CameraEntryArray updateCamerasInMemory(DirectoryState& directory, const model::CameraEntryArray& cameras);
    static std::vector<std::string> removeCamerasInMemory(DirectoryState& directory, const std::vector<std::string>& nodeIds);
    static model::CameraDirectoryRelationArray addCameraRelationsInMemory(DirectoryState& directory, const model::CameraDirectoryRelationArray& relations);
    static model::CameraDirectoryRelationArray updateCameraRelationsInMemory(DirectoryState& directory, const model::CameraDirectoryRelationArray& relations);
    static std::vector<std::string> removeCameraRelationsInMemory(DirectoryState& directory, const std::vector<std::string>& relationIds);

    mutable std::mutex mMutex;
    std::unordered_map<std::string, DirectoryState> mDirectories;
    const std::unique_ptr<CameraDirectoryDBAccess> mCameraDirectoryDBAccess;
};

} // namespace ucf::service
