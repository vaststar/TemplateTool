#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <commonhead/utilities/VMNotificationHelper/IVMNotificationHelper.h>
#include <commonhead/viewmodels/ViewModelCore/IViewModel.h>
#include <commonhead/viewmodels/MediaCameraViewModel/CameraSource.h>

#include <commonhead/viewmodels/CameraDirectoryViewModel/ICameraDirectoryTreeModel.h>

namespace commonHead::viewModels {

class ICameraDirectoryViewModelCallback
{
public:
    ICameraDirectoryViewModelCallback() = default;
    ICameraDirectoryViewModelCallback(const ICameraDirectoryViewModelCallback&) = delete;
    ICameraDirectoryViewModelCallback(ICameraDirectoryViewModelCallback&&) = delete;
    ICameraDirectoryViewModelCallback& operator=(const ICameraDirectoryViewModelCallback&) = delete;
    ICameraDirectoryViewModelCallback& operator=(ICameraDirectoryViewModelCallback&&) = delete;
    virtual ~ICameraDirectoryViewModelCallback() = default;

public:
    // Directory data is fully loaded (the service finished its initial DB-driven load and
    // this VM has populated its tree). Only fired once per successful load; subscribers
    // that join after the load is already done should call isCameraDirectoryReady() to
    // detect that state instead of waiting for this callback.
    virtual void onCameraDirectoryReady() {}

    // The previous directory and selection have been cleared.
    virtual void onCameraDirectoryInvalidated() {}

    // Directory load failed; the VM keeps whatever data it had and the caller can retry
    // by triggering a reload through the service.
    virtual void onCameraDirectoryLoadFailed(model::CameraDirectoryLoadError /*error*/) {}

    // ===== Incremental node events (same shape as the service callbacks, payload translated
    // to the VM types). =====
    virtual void onCameraGroupsAdded(const std::vector<model::CameraDirectoryNodeData>& /*groups*/) {}
    virtual void onCameraGroupsUpdated(const std::vector<model::CameraDirectoryNodeData>& /*groups*/) {}
    virtual void onCameraGroupsRemoved(const std::vector<std::string>& /*nodeIds*/) {}

    virtual void onCamerasAdded(const std::vector<model::CameraDirectoryNodeData>& /*cameras*/) {}
    virtual void onCamerasUpdated(const std::vector<model::CameraDirectoryNodeData>& /*cameras*/) {}
    virtual void onCamerasRemoved(const std::vector<std::string>& /*nodeIds*/) {}

    // ===== Incremental relation events. =====
    virtual void onCameraRelationsAdded(const std::vector<model::CameraDirectoryRelationData>& /*relations*/) {}
    virtual void onCameraRelationsUpdated(const std::vector<model::CameraDirectoryRelationData>& /*relations*/) {}
    // childIds covers only the relations that belonged to this VM slice; the VM has
    // translated the service-emitted relationIds back to childIds before firing.
    virtual void onCameraRelationsRemoved(const std::vector<std::string>& /*childIds*/) {}

    // The VM-owned current selection changed. Empty nodeId means selection was cleared
    // (e.g. the previously selected camera was removed). Fired after de-duplication, so
    // subscribers can treat every invocation as a real state change.
    virtual void onCurrentCameraChanged(const std::string& /*nodeId*/) {}
};

class ICameraDirectoryViewModel
    : public IViewModel
    , public virtual commonHead::utilities::IVMNotificationHelper<ICameraDirectoryViewModelCallback>
{
public:
    using IViewModel::IViewModel;
    ICameraDirectoryViewModel(const ICameraDirectoryViewModel&) = delete;
    ICameraDirectoryViewModel(ICameraDirectoryViewModel&&) = delete;
    ICameraDirectoryViewModel& operator=(const ICameraDirectoryViewModel&) = delete;
    ICameraDirectoryViewModel& operator=(ICameraDirectoryViewModel&&) = delete;
    virtual ~ICameraDirectoryViewModel() = default;

public:
    virtual std::string getViewModelName() const override = 0;

    // ===== Read =====
    [[nodiscard]] virtual model::CameraDirectoryTreePtr getCameraTree() const = 0;
    [[nodiscard]] virtual std::optional<model::CameraSource> getCameraSource(const std::string& nodeId) const = 0;

    // True after the VM tree has been populated from a successful service load. Late
    // subscribers should check this on init / on registration; if true, they should read
    // the current tree directly because onCameraDirectoryReady will not be re-fired.
    [[nodiscard]] virtual bool isCameraDirectoryReady() const = 0;

    // Changes when the directory is invalidated. Callers can reject actions captured
    // against a previous directory even if the same node ID exists again.
    [[nodiscard]] virtual std::uint64_t getDirectoryGeneration() const = 0;

    // The current selected camera node id (empty if none). This is VM-owned UI state
    // shared by all subscribers of this VM instance. Multi-window setups create separate
    // VM instances and therefore have independent selections; the underlying Service is
    // shared but does not store selection.
    [[nodiscard]] virtual std::string getCurrentCameraId() const = 0;

    // ===== Create / remove permissions =====
    // Whether a node of the given type may be created directly under parentId. An empty
    // parentId means the virtual root. Mirrors canMoveCameraNode: the rule lives in the VM
    // so the UI does not have to re-encode business constraints. Only Group nodes can hold
    // children, so a non-empty parentId must resolve to a known Group.
    [[nodiscard]] virtual bool canAddCameraNode(const std::string& parentId,
                                                model::CameraDirectoryNodeType type) const = 0;

    // Whether the node may be removed. False for unknown ids and the virtual root.
    [[nodiscard]] virtual bool canRemoveCameraNode(const std::string& nodeId) const = 0;

    // ===== Write: Groups =====
    virtual void addCameraGroup(const std::string& nodeId, const std::string& displayName) = 0;
    virtual void updateCameraGroup(const std::string& nodeId, const std::string& displayName) = 0;
    virtual void removeCameraGroups(const std::vector<std::string>& nodeIds) = 0;

    // ===== Write: Cameras =====
    virtual void addCamera(const std::string& nodeId,
                           const std::string& displayName,
                           const model::CameraSource& source) = 0;
    virtual void updateCamera(const std::string& nodeId,
                              const std::string& displayName,
                              const model::CameraSource& source) = 0;
    virtual void removeCameras(const std::vector<std::string>& nodeIds) = 0;

    // ===== Write: Relations (each child has exactly one parent) =====
    virtual void addRelation(const std::string& parentId, const std::string& childId) = 0;
    virtual void updateRelation(const std::string& parentId, const std::string& childId) = 0;
    virtual void removeRelations(const std::vector<std::string>& childIds) = 0;

    // ===== Drag-drop / re-parent =====
    // Pre-flight check for a drag-drop reparent. Returns true when moving `childId` to
    // become a direct child of `newParentId` would produce a legal tree. Empty
    // `newParentId` means "move to root" and is always allowed for a known node.
    // Rejects: unknown ids, no-op moves (already at that parent), cycles (newParentId
    // is a descendant of childId), and dropping a node onto itself.
    [[nodiscard]] virtual bool canMoveCameraNode(const std::string& childId,
                                                 const std::string& newParentId) const = 0;
    // Apply the move. Internally routes to addRelation / updateRelation /
    // removeRelations depending on the current parent and `newParentId`. No-op when
    // canMoveCameraNode returns false.
    virtual void moveCameraNode(const std::string& childId, const std::string& newParentId) = 0;

    // ===== Selection =====
    // Set the current selected camera node. Pass an empty string to clear selection.
    // Non-camera ids and unknown ids are ignored. Same-as-current calls are deduped.
    // Successful changes fire onCurrentCameraChanged; this is the single funnel point
    // for selection metrics / analytics.
    virtual void selectCamera(const std::string& nodeId) = 0;
};

} // namespace commonHead::viewModels
