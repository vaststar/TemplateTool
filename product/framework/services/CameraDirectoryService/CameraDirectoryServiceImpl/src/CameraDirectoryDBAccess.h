#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "CameraDirectoryEntities.h"

namespace ucf::framework {
    class ICoreFramework;
    using ICoreFrameworkWPtr = std::weak_ptr<ICoreFramework>;
}

namespace ucf::service {

// Database read/write only: converts in-memory objects <-> database rows. Holds no cache.
class CameraDirectoryDBAccess
{
public:
    using LoadGroupsCallback    = std::function<void(const model::CameraGroupArray&)>;
    using LoadCamerasCallback   = std::function<void(const model::CameraEntryArray&)>;
    using LoadRelationsCallback = std::function<void(const model::CameraDirectoryRelationArray&)>;

    explicit CameraDirectoryDBAccess(ucf::framework::ICoreFrameworkWPtr coreFramework);
    ~CameraDirectoryDBAccess() = default;
    CameraDirectoryDBAccess(const CameraDirectoryDBAccess&) = delete;
    CameraDirectoryDBAccess(CameraDirectoryDBAccess&&) = delete;
    CameraDirectoryDBAccess& operator=(const CameraDirectoryDBAccess&) = delete;
    CameraDirectoryDBAccess& operator=(CameraDirectoryDBAccess&&) = delete;

public:
    // ===== Load (async) =====
    void loadCameraGroups(const std::string& dbId, LoadGroupsCallback callback) const;
    void loadCameras(const std::string& dbId, LoadCamerasCallback callback) const;
    void loadCameraRelations(const std::string& dbId, LoadRelationsCallback callback) const;

    // ===== Persist (sync) =====
    void insertCameraGroups(const std::string& dbId, const model::CameraGroupArray& groups) const;
    void updateCameraGroup(const std::string& dbId, const model::ICameraGroupPtr& group) const;
    void deleteCameraGroup(const std::string& dbId, const std::string& nodeId) const;

    void insertCameras(const std::string& dbId, const model::CameraEntryArray& cameras) const;
    void updateCamera(const std::string& dbId, const model::ICameraEntryPtr& entry) const;
    void deleteCamera(const std::string& dbId, const std::string& nodeId) const;

    void insertCameraRelations(const std::string& dbId, const model::CameraDirectoryRelationArray& relations) const;
    void updateCameraRelation(const std::string& dbId, const model::ICameraDirectoryRelationPtr& relation) const;
    void deleteCameraRelation(const std::string& dbId, const std::string& relationId) const;

private:
    const ucf::framework::ICoreFrameworkWPtr mCoreFrameworkWPtr;
};

} // namespace ucf::service
