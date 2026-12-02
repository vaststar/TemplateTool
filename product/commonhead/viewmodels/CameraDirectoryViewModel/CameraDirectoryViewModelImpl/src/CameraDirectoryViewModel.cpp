#include "CameraDirectoryViewModel.h"
#include "LoggerDefine.h"

#include <algorithm>
#include <utility>

#include <ucf/services/CameraDirectoryService/ICameraDirectoryService.h>
#include <ucf/services/CameraDirectoryService/ICameraDirectoryEntities.h>
#include <ucf/services/MediaService/MediaTypes.h>

#include <commonhead/CommonHeadFramework/ICommonHeadFramework.h>
#include <commonhead/ServiceLocator/IServiceLocator.h>
#include <commonhead/viewmodels/CameraDirectoryViewModel/CameraDirectoryViewModelCreator.h>

#include "CameraDirectoryViewModelUtils.h"

namespace commonHead::viewModels {

namespace impl {

std::shared_ptr<ICameraDirectoryViewModel> createCameraDirectoryViewModel(
    commonHead::ICommonHeadFrameworkWptr commonHeadFramework)
{
    return std::make_shared<CameraDirectoryViewModel>(commonHeadFramework);
}

} // namespace impl

CameraDirectoryViewModel::CameraDirectoryViewModel(commonHead::ICommonHeadFrameworkWptr commonHeadFramework)
    : ICameraDirectoryViewModel(commonHeadFramework)
{
    CAMERA_DIRECTORY_VIEW_MODEL_LOG_DEBUG("CameraDirectoryViewModel constructed, address: " << this);
}

CameraDirectoryViewModel::~CameraDirectoryViewModel()
{
    CAMERA_DIRECTORY_VIEW_MODEL_LOG_DEBUG("CameraDirectoryViewModel destroying, address: " << this);
}

std::string CameraDirectoryViewModel::getViewModelName() const
{
    return "CameraDirectoryViewModel";
}

void CameraDirectoryViewModel::init()
{
    auto service = lockService();
    if (!service)
    {
        CAMERA_DIRECTORY_VIEW_MODEL_LOG_ERROR("CameraDirectoryViewModel init: service not available");
        return;
    }
    // Register first so we do not miss any change event that arrives between the
    // isCameraDirectoryReady() probe and the load decision below.
    service->registerCallback(
        std::static_pointer_cast<ucf::service::ICameraDirectoryServiceCallback>(shared_from_this()));

    const auto generation = getDirectoryGeneration();
    if (service->isCameraDirectoryReady())
    {
        // Late subscriber: the service already finished its load and will not re-fire
        // onCameraDirectoryReady, so build the tree synchronously from the current snapshot.
        CAMERA_DIRECTORY_VIEW_MODEL_LOG_DEBUG("CameraDirectoryViewModel init: service already ready, rebuilding tree synchronously");
        rebuildTreeFromService(generation);
    }
    else
    {
        // Trigger the load (idempotent if it is already in progress); the tree will be
        // built when onCameraDirectoryReady is delivered.
        CAMERA_DIRECTORY_VIEW_MODEL_LOG_DEBUG("CameraDirectoryViewModel init: requesting service to load camera directory");
        service->loadCameraDirectory();
    }
}

std::shared_ptr<ucf::service::ICameraDirectoryService> CameraDirectoryViewModel::lockService() const
{
    if (auto framework = getCommonHeadFramework().lock())
    {
        if (auto locator = framework->getServiceLocator())
        {
            return locator->getCameraDirectoryService().lock();
        }
    }
    return nullptr;
}

void CameraDirectoryViewModel::rebuildTreeFromService(std::uint64_t generation)
{
    auto service = lockService();
    if (!service)
    {
        CAMERA_DIRECTORY_VIEW_MODEL_LOG_ERROR("rebuildTreeFromService skipped: service not available");
        return;
    }
    if (generation != 0 && !service->isCameraDirectoryReady())
    {
        return;
    }
    auto groups    = service->getCameraGroups();
    auto cameras   = service->getCameras();
    auto relations = service->getCameraRelations();
    CAMERA_DIRECTORY_VIEW_MODEL_LOG_DEBUG("rebuildTreeFromService, groups:" << groups.size()
                         << ", cameras:" << cameras.size()
                         << ", relations:" << relations.size());

    auto tree = std::make_shared<model::CameraDirectoryTree>(groups, cameras, relations);
    {
        std::scoped_lock lock(mDirectoryMutex);
        if (generation != mDirectoryGeneration)
        {
            return;
        }
        mTree = std::move(tree);
    }
    if (generation == getDirectoryGeneration())
    {
        fireNotification(&ICameraDirectoryViewModelCallback::onCameraDirectoryReady);
    }
}

template <typename Update>
bool CameraDirectoryViewModel::updateTree(std::uint64_t generation, Update update)
{
    std::unique_lock lock(mDirectoryMutex);
    if (generation != mDirectoryGeneration)
    {
        return false;
    }
    if (mTree)
    {
        update(*mTree);
        lock.unlock();
        return generation == getDirectoryGeneration();
    }
    lock.unlock();

    if (generation == 0)
    {
        // An initial legacy delta may arrive before the first Ready. Once a directory
        // has been invalidated, only its successor's Ready may rebuild the tree.
        rebuildTreeFromService(generation);
    }
    return false;
}

std::shared_ptr<model::CameraDirectoryTree> CameraDirectoryViewModel::snapshotTree() const
{
    std::scoped_lock lk(mDirectoryMutex);
    return mTree;
}

model::CameraDirectoryTreeNodePtr CameraDirectoryViewModel::findNode(
    const std::shared_ptr<model::CameraDirectoryTree>& tree, const std::string& id) const
{
    if (!tree)
    {
        return nullptr;
    }
    return tree->findNodeById(id);
}

// ===== Read =====

model::CameraDirectoryTreePtr CameraDirectoryViewModel::getCameraTree() const
{
    std::scoped_lock lk(mDirectoryMutex);
    return std::static_pointer_cast<model::ICameraDirectoryTree>(mTree);
}

std::optional<model::CameraSource> CameraDirectoryViewModel::getCameraSource(const std::string& nodeId) const
{
    auto service = lockService();
    if (!service)
    {
        return std::nullopt;
    }
    auto entry = service->getCamera(nodeId);
    if (!entry)
    {
        return std::nullopt;
    }
    return utils::toVMSource(entry->getSource());
}

bool CameraDirectoryViewModel::isCameraDirectoryReady() const
{
    std::scoped_lock lk(mDirectoryMutex);
    return static_cast<bool>(mTree);
}

std::uint64_t CameraDirectoryViewModel::getDirectoryGeneration() const
{
    std::scoped_lock lock(mDirectoryMutex);
    return mDirectoryGeneration;
}

std::string CameraDirectoryViewModel::getCurrentCameraId() const
{
    std::scoped_lock lk(mDirectoryMutex);
    return mCurrentCameraId;
}

// ===== Selection =====

void CameraDirectoryViewModel::selectCamera(const std::string& nodeId)
{
    const auto generation = getDirectoryGeneration();
    // Empty id is a valid "clear" command; non-empty must resolve to an actual camera.
    if (!nodeId.empty())
    {
        auto service = lockService();
        if (!service || !service->getCamera(nodeId))
        {
            CAMERA_DIRECTORY_VIEW_MODEL_LOG_WARN("selectCamera ignored: not a known camera, nodeId:" << nodeId);
            return;
        }
    }

    {
        std::scoped_lock lk(mDirectoryMutex);
        if (generation != mDirectoryGeneration ||
            (!nodeId.empty() && generation != 0 && !mTree) || mCurrentCameraId == nodeId)
        {
            return;
        }
        mCurrentCameraId = nodeId;
    }
    // Single funnel for selection metrics / analytics hooks.
    CAMERA_DIRECTORY_VIEW_MODEL_LOG_INFO("selectCamera: nodeId:" << (nodeId.empty() ? "<cleared>" : nodeId));
    if (generation == getDirectoryGeneration())
    {
        fireNotification(&ICameraDirectoryViewModelCallback::onCurrentCameraChanged, nodeId);
    }
}

// ===== Create / remove permissions =====

bool CameraDirectoryViewModel::canAddCameraNode(const std::string& parentId,
                                                model::CameraDirectoryNodeType /*type*/) const
{
    // Root is always a valid parent for either node type.
    if (parentId.empty())
    {
        return true;
    }
    auto parent = findNode(snapshotTree(), parentId);
    if (!parent)
    {
        return false;
    }
    // Only group nodes can hold children.
    return parent->getNodeData().type == model::CameraDirectoryNodeType::Group;
}

bool CameraDirectoryViewModel::canRemoveCameraNode(const std::string& nodeId) const
{
    if (nodeId.empty())
    {
        return false;
    }
    return findNode(snapshotTree(), nodeId) != nullptr;
}

// ===== Write: Groups =====

void CameraDirectoryViewModel::addCameraGroup(const std::string& nodeId, const std::string& displayName)
{
    auto service = lockService();
    if (!service)
    {
        CAMERA_DIRECTORY_VIEW_MODEL_LOG_ERROR("addCameraGroup ignored: service not available, nodeId:" << nodeId);
        return;
    }
    CAMERA_DIRECTORY_VIEW_MODEL_LOG_DEBUG("addCameraGroup, nodeId:" << nodeId << ", displayName:" << displayName);
    ucf::service::model::CameraGroupArray groups{
        std::make_shared<utils::VMCameraGroup>(nodeId, displayName)
    };
    service->addCameraGroups(groups);
}

void CameraDirectoryViewModel::updateCameraGroup(const std::string& nodeId, const std::string& displayName)
{
    auto service = lockService();
    if (!service)
    {
        CAMERA_DIRECTORY_VIEW_MODEL_LOG_ERROR("updateCameraGroup ignored: service not available, nodeId:" << nodeId);
        return;
    }
    CAMERA_DIRECTORY_VIEW_MODEL_LOG_DEBUG("updateCameraGroup, nodeId:" << nodeId << ", displayName:" << displayName);
    ucf::service::model::CameraGroupArray groups{
        std::make_shared<utils::VMCameraGroup>(nodeId, displayName)
    };
    service->updateCameraGroups(groups);
}

void CameraDirectoryViewModel::removeCameraGroups(const std::vector<std::string>& nodeIds)
{
    auto service = lockService();
    if (!service)
    {
        CAMERA_DIRECTORY_VIEW_MODEL_LOG_ERROR("removeCameraGroups ignored: service not available, count:" << nodeIds.size());
        return;
    }
    CAMERA_DIRECTORY_VIEW_MODEL_LOG_DEBUG("removeCameraGroups, count:" << nodeIds.size());
    service->removeCameraGroups(nodeIds);
}

// ===== Write: Cameras =====

void CameraDirectoryViewModel::addCamera(const std::string& nodeId,
                                         const std::string& displayName,
                                         const model::CameraSource& source)
{
    auto service = lockService();
    if (!service)
    {
        CAMERA_DIRECTORY_VIEW_MODEL_LOG_ERROR("addCamera ignored: service not available, nodeId:" << nodeId);
        return;
    }
    CAMERA_DIRECTORY_VIEW_MODEL_LOG_DEBUG("addCamera, nodeId:" << nodeId << ", displayName:" << displayName);
    ucf::service::model::CameraEntryArray cameras{
        std::make_shared<utils::VMCameraEntry>(
            nodeId, displayName,
            utils::toServiceSource(source))
    };
    service->addCameras(cameras);
}

void CameraDirectoryViewModel::updateCamera(const std::string& nodeId,
                                            const std::string& displayName,
                                            const model::CameraSource& source)
{
    auto service = lockService();
    if (!service)
    {
        CAMERA_DIRECTORY_VIEW_MODEL_LOG_ERROR("updateCamera ignored: service not available, nodeId:" << nodeId);
        return;
    }
    CAMERA_DIRECTORY_VIEW_MODEL_LOG_DEBUG("updateCamera, nodeId:" << nodeId << ", displayName:" << displayName);
    ucf::service::model::CameraEntryArray cameras{
        std::make_shared<utils::VMCameraEntry>(
            nodeId, displayName,
            utils::toServiceSource(source))
    };
    service->updateCameras(cameras);
}

void CameraDirectoryViewModel::removeCameras(const std::vector<std::string>& nodeIds)
{
    auto service = lockService();
    if (!service)
    {
        CAMERA_DIRECTORY_VIEW_MODEL_LOG_ERROR("removeCameras ignored: service not available, count:" << nodeIds.size());
        return;
    }
    CAMERA_DIRECTORY_VIEW_MODEL_LOG_DEBUG("removeCameras, count:" << nodeIds.size());
    service->removeCameras(nodeIds);
}

// ===== Write: Relations =====

void CameraDirectoryViewModel::addRelation(const std::string& parentId, const std::string& childId)
{
    auto service = lockService();
    if (!service)
    {
        CAMERA_DIRECTORY_VIEW_MODEL_LOG_ERROR("addRelation ignored: service not available, childId:" << childId);
        return;
    }
    CAMERA_DIRECTORY_VIEW_MODEL_LOG_DEBUG("addRelation, parentId:" << parentId << ", childId:" << childId);
    // relationId left empty: the service mints a UUID for the brand-new row.
    ucf::service::model::CameraDirectoryRelationArray relations{
        std::make_shared<utils::VMCameraDirectoryRelation>(std::string{}, parentId, childId)
    };
    service->addCameraRelations(relations);
}

void CameraDirectoryViewModel::updateRelation(const std::string& parentId, const std::string& childId)
{
    auto service = lockService();
    if (!service)
    {
        CAMERA_DIRECTORY_VIEW_MODEL_LOG_ERROR("updateRelation ignored: service not available, childId:" << childId);
        return;
    }
    // The service identifies relation rows by RELATION_ID; look up the surrogate key
    // that the tree already remembers for this child.
    std::string relationId;
    {
        std::scoped_lock lk(mDirectoryMutex);
        if (mTree)
        {
            relationId = mTree->getRelationIdByChildId(childId);
        }
    }
    if (relationId.empty())
    {
        CAMERA_DIRECTORY_VIEW_MODEL_LOG_WARN("updateRelation: no existing relation for childId:" << childId
                            << ", routing to addRelation instead");
        addRelation(parentId, childId);
        return;
    }
    CAMERA_DIRECTORY_VIEW_MODEL_LOG_DEBUG("updateRelation, relationId:" << relationId
                         << ", parentId:" << parentId << ", childId:" << childId);
    ucf::service::model::CameraDirectoryRelationArray relations{
        std::make_shared<utils::VMCameraDirectoryRelation>(relationId, parentId, childId)
    };
    service->updateCameraRelations(relations);
}

void CameraDirectoryViewModel::removeRelations(const std::vector<std::string>& childIds)
{
    auto service = lockService();
    if (!service)
    {
        CAMERA_DIRECTORY_VIEW_MODEL_LOG_ERROR("removeRelations ignored: service not available, count:" << childIds.size());
        return;
    }
    // Translate childIds known to this VM into the RELATION_IDs the service expects.
    // Unknown childIds (already at root, or owned by a sibling VM) are silently skipped.
    std::vector<std::string> relationIds;
    relationIds.reserve(childIds.size());
    {
        std::scoped_lock lk(mDirectoryMutex);
        if (mTree)
        {
            for (const auto& childId : childIds)
            {
                auto rid = mTree->getRelationIdByChildId(childId);
                if (!rid.empty())
                {
                    relationIds.push_back(std::move(rid));
                }
            }
        }
    }
    CAMERA_DIRECTORY_VIEW_MODEL_LOG_DEBUG("removeRelations, childIds:" << childIds.size()
                         << ", resolved relationIds:" << relationIds.size());
    if (relationIds.empty())
    {
        return;
    }
    service->removeCameraRelations(relationIds);
}

// ===== Drag-drop / re-parent =====

bool CameraDirectoryViewModel::canMoveCameraNode(const std::string& childId,
                                                 const std::string& newParentId) const
{
    if (childId.empty() || childId == newParentId)
    {
        return false;
    }
    auto snapshot = snapshotTree();
    auto child = findNode(snapshot, childId);
    if (!child)
    {
        return false;
    }
    // Empty newParentId = move to root, always allowed for any known node.
    if (!newParentId.empty())
    {
        auto parent = findNode(snapshot, newParentId);
        if (!parent)
        {
            return false;
        }
        // Only groups can contain other nodes.
        if (parent->getNodeData().type != model::CameraDirectoryNodeType::Group)
        {
            return false;
        }
        // Reject cycle: newParent must not be a descendant of child.
        if (utils::isAncestorOf(snapshot, childId, newParentId))
        {
            return false;
        }
    }
    // No-op move (already at requested parent) -> reject so caller doesn't issue a
    // wasted update round-trip.
    auto currentParent = child->getParent().lock();
    const std::string currentParentId = currentParent ? currentParent->getNodeData().id : std::string{};
    if (currentParentId == newParentId)
    {
        return false;
    }
    return true;
}

void CameraDirectoryViewModel::moveCameraNode(const std::string& childId, const std::string& newParentId)
{
    if (!canMoveCameraNode(childId, newParentId))
    {
        CAMERA_DIRECTORY_VIEW_MODEL_LOG_DEBUG("moveCameraNode rejected, childId:" << childId
                             << ", newParentId:" << (newParentId.empty() ? "<root>" : newParentId));
        return;
    }
    // Decide which write primitive to use based on current state.
    std::string currentRelationId;
    {
        std::scoped_lock lk(mDirectoryMutex);
        if (mTree)
        {
            currentRelationId = mTree->getRelationIdByChildId(childId);
        }
    }
    CAMERA_DIRECTORY_VIEW_MODEL_LOG_INFO("moveCameraNode, childId:" << childId
                        << ", newParentId:" << (newParentId.empty() ? "<root>" : newParentId)
                        << ", existingRelationId:" << (currentRelationId.empty() ? "<none>" : currentRelationId));
    if (newParentId.empty())
    {
        // Move to root = drop the relation row entirely. removeRelations does the
        // child->relationId translation internally.
        removeRelations({childId});
        return;
    }
    if (currentRelationId.empty())
    {
        // Currently at root, no relation row yet -> add one.
        addRelation(newParentId, childId);
    }
    else
    {
        // Re-parent the existing relation row.
        updateRelation(newParentId, childId);
    }
}

// ===== ICameraDirectoryServiceCallback: apply incremental updates then forward to VM subscribers =====

void CameraDirectoryViewModel::onCameraDirectoryReady()
{
    const auto generation = getDirectoryGeneration();
    CAMERA_DIRECTORY_VIEW_MODEL_LOG_DEBUG("onCameraDirectoryReady received from service");
    rebuildTreeFromService(generation);
}

void CameraDirectoryViewModel::onCameraDirectoryInvalidated()
{
    bool clearedSelection;
    std::uint64_t generation;
    {
        std::scoped_lock lock(mDirectoryMutex);
        generation = ++mDirectoryGeneration;
        mTree.reset();
        clearedSelection = !mCurrentCameraId.empty();
        mCurrentCameraId.clear();
    }
    fireNotification(&ICameraDirectoryViewModelCallback::onCameraDirectoryInvalidated);
    if (clearedSelection && generation == getDirectoryGeneration() && getCurrentCameraId().empty())
    {
        fireNotification(&ICameraDirectoryViewModelCallback::onCurrentCameraChanged, std::string{});
    }
}

void CameraDirectoryViewModel::onCameraDirectoryLoadFailed(ucf::service::CameraDirectoryLoadError error)
{
    CAMERA_DIRECTORY_VIEW_MODEL_LOG_ERROR("onCameraDirectoryLoadFailed received from service, error:" << static_cast<int>(error));
    fireNotification(&ICameraDirectoryViewModelCallback::onCameraDirectoryLoadFailed, utils::toVMLoadError(error));
}

void CameraDirectoryViewModel::onCameraGroupsAdded(const ucf::service::model::CameraGroupArray& groups)
{
    const auto generation = getDirectoryGeneration();
    const auto vmGroups = utils::toVMNodeDatas(groups);
    const bool applied = updateTree(generation, [&](auto& tree) { tree.addNodes(vmGroups); });
    if (applied)
    {
        fireNotification(&ICameraDirectoryViewModelCallback::onCameraGroupsAdded, vmGroups);
    }
}

void CameraDirectoryViewModel::onCameraGroupsUpdated(const ucf::service::model::CameraGroupArray& groups)
{
    const auto generation = getDirectoryGeneration();
    const auto vmGroups = utils::toVMNodeDatas(groups);
    const bool applied = updateTree(generation, [&](auto& tree) { tree.updateNodes(vmGroups); });
    if (applied)
    {
        fireNotification(&ICameraDirectoryViewModelCallback::onCameraGroupsUpdated, vmGroups);
    }
}

void CameraDirectoryViewModel::onCameraGroupsRemoved(const std::vector<std::string>& nodeIds)
{
    const auto generation = getDirectoryGeneration();
    const bool applied = updateTree(generation, [&](auto& tree) { tree.removeNodes(nodeIds); });
    if (applied)
    {
        fireNotification(&ICameraDirectoryViewModelCallback::onCameraGroupsRemoved, nodeIds);
    }
}

void CameraDirectoryViewModel::onCamerasAdded(const ucf::service::model::CameraEntryArray& cameras)
{
    const auto generation = getDirectoryGeneration();
    const auto vmCameras = utils::toVMNodeDatas(cameras);
    const bool applied = updateTree(generation, [&](auto& tree) { tree.addNodes(vmCameras); });
    if (applied)
    {
        fireNotification(&ICameraDirectoryViewModelCallback::onCamerasAdded, vmCameras);
    }
}

void CameraDirectoryViewModel::onCamerasUpdated(const ucf::service::model::CameraEntryArray& cameras)
{
    const auto generation = getDirectoryGeneration();
    const auto vmCameras = utils::toVMNodeDatas(cameras);
    const bool applied = updateTree(generation, [&](auto& tree) { tree.updateNodes(vmCameras); });
    if (applied)
    {
        fireNotification(&ICameraDirectoryViewModelCallback::onCamerasUpdated, vmCameras);
    }
}

void CameraDirectoryViewModel::onCamerasRemoved(const std::vector<std::string>& nodeIds)
{
    const auto generation = getDirectoryGeneration();
    bool clearedSelection = false;
    const bool applied = updateTree(generation, [&](auto& tree) {
        tree.removeNodes(nodeIds);
        if (!mCurrentCameraId.empty() &&
            std::find(nodeIds.begin(), nodeIds.end(), mCurrentCameraId) != nodeIds.end())
        {
            mCurrentCameraId.clear();
            clearedSelection = true;
        }
    });
    if (!applied)
    {
        return;
    }
    fireNotification(&ICameraDirectoryViewModelCallback::onCamerasRemoved, nodeIds);
    if (clearedSelection && generation == getDirectoryGeneration())
    {
        fireNotification(&ICameraDirectoryViewModelCallback::onCurrentCameraChanged, std::string{});
    }
}

void CameraDirectoryViewModel::onCameraRelationsAdded(const ucf::service::model::CameraDirectoryRelationArray& relations)
{
    const auto generation = getDirectoryGeneration();
    const auto vmRelations = utils::toVMRelations(relations);
    const bool applied = updateTree(generation, [&](auto& tree) { tree.setRelations(vmRelations); });
    if (applied)
    {
        fireNotification(&ICameraDirectoryViewModelCallback::onCameraRelationsAdded, vmRelations);
    }
}

void CameraDirectoryViewModel::onCameraRelationsUpdated(const ucf::service::model::CameraDirectoryRelationArray& relations)
{
    const auto generation = getDirectoryGeneration();
    const auto vmRelations = utils::toVMRelations(relations);
    const bool applied = updateTree(generation, [&](auto& tree) { tree.setRelations(vmRelations); });
    if (applied)
    {
        fireNotification(&ICameraDirectoryViewModelCallback::onCameraRelationsUpdated, vmRelations);
    }
}

void CameraDirectoryViewModel::onCameraRelationsRemoved(const std::vector<std::string>& relationIds)
{
    const auto generation = getDirectoryGeneration();
    // Translate service relation IDs back to child IDs for VM subscribers.
    std::vector<std::string> childIds;
    const bool applied = updateTree(generation, [&](auto& tree) {
        childIds.reserve(relationIds.size());
        for (const auto& relationId : relationIds)
        {
            auto childId = tree.takeChildIdByRelationId(relationId);
            if (!childId.empty())
            {
                childIds.push_back(std::move(childId));
            }
        }
        tree.clearRelations(childIds);
    });
    if (applied && !childIds.empty())
    {
        fireNotification(&ICameraDirectoryViewModelCallback::onCameraRelationsRemoved, childIds);
    }
}

} // namespace commonHead::viewModels
