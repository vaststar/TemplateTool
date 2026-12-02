#include "CameraDirectoryModel.h"

#include <atomic>
#include <utility>

#include <ucf/utilities/UUIDUtils/UUIDUtils.h>

#include "CameraDirectoryDBAccess.h"

namespace ucf::service {

CameraDirectoryModel::CameraDirectoryModel(ucf::framework::ICoreFrameworkWPtr coreFramework)
    : mCameraDirectoryDBAccess(std::make_unique<CameraDirectoryDBAccess>(coreFramework))
{
}

CameraDirectoryModel::~CameraDirectoryModel() = default;

// ===== Read =====

model::CameraGroupArray CameraDirectoryModel::getCameraGroups(const std::string& userId) const
{
    model::CameraGroupArray result;
    std::scoped_lock lock(mMutex);
    const auto directory = mDirectories.find(userId);
    if (directory == mDirectories.end())
    {
        return {};
    }
    result.reserve(directory->second.groups.size());
    for (const auto& [_, group] : directory->second.groups)
    {
        result.push_back(group);
    }
    return result;
}

model::CameraEntryArray CameraDirectoryModel::getCameras(const std::string& userId) const
{
    model::CameraEntryArray result;
    std::scoped_lock lock(mMutex);
    const auto directory = mDirectories.find(userId);
    if (directory == mDirectories.end())
    {
        return {};
    }
    result.reserve(directory->second.cameras.size());
    for (const auto& [_, entry] : directory->second.cameras)
    {
        result.push_back(entry);
    }
    return result;
}

model::CameraDirectoryRelationArray CameraDirectoryModel::getCameraRelations(const std::string& userId) const
{
    model::CameraDirectoryRelationArray result;
    std::scoped_lock lock(mMutex);
    const auto directory = mDirectories.find(userId);
    if (directory == mDirectories.end())
    {
        return {};
    }
    result.reserve(directory->second.relations.size());
    for (const auto& [_, relation] : directory->second.relations)
    {
        result.push_back(relation);
    }
    return result;
}

model::ICameraGroupPtr CameraDirectoryModel::getCameraGroup(const std::string& userId, const std::string& nodeId) const
{
    std::scoped_lock lock(mMutex);
    const auto directory = mDirectories.find(userId);
    if (directory == mDirectories.end())
    {
        return {};
    }
    auto it = directory->second.groups.find(nodeId);
    if (it == directory->second.groups.end())
    {
        return nullptr;
    }
    return it->second;
}

model::ICameraEntryPtr CameraDirectoryModel::getCamera(const std::string& userId, const std::string& nodeId) const
{
    std::scoped_lock lock(mMutex);
    const auto directory = mDirectories.find(userId);
    if (directory == mDirectories.end())
    {
        return {};
    }
    auto it = directory->second.cameras.find(nodeId);
    if (it == directory->second.cameras.end())
    {
        return nullptr;
    }
    return it->second;
}

// ===== Memory primitives =====

model::CameraGroupArray CameraDirectoryModel::addCameraGroupsInMemory(DirectoryState& directory, const model::CameraGroupArray& groups)
{
    model::CameraGroupArray accepted;
    accepted.reserve(groups.size());
    for (const auto& group : groups)
    {
        if (!group)
        {
            continue;
        }
        const std::string nodeId = group->getNodeId();
        if (nodeId.empty() || directory.groups.find(nodeId) != directory.groups.end())
        {
            continue;
        }
        auto impl = std::make_shared<model::CameraGroupImpl>(
            nodeId, group->getDisplayName(), group->getNodeStatus());
        directory.groups.emplace(nodeId, impl);
        accepted.push_back(impl);
    }
    return accepted;
}

model::CameraGroupArray CameraDirectoryModel::updateCameraGroupsInMemory(DirectoryState& directory, const model::CameraGroupArray& groups)
{
    model::CameraGroupArray accepted;
    accepted.reserve(groups.size());
    for (const auto& group : groups)
    {
        if (!group)
        {
            continue;
        }
        auto it = directory.groups.find(group->getNodeId());
        if (it == directory.groups.end())
        {
            continue;
        }
        it->second->setDisplayName(group->getDisplayName());
        it->second->setNodeStatus(group->getNodeStatus());
        accepted.push_back(it->second);
    }
    return accepted;
}

std::vector<std::string> CameraDirectoryModel::removeCameraGroupsInMemory(DirectoryState& directory, const std::vector<std::string>& nodeIds)
{
    std::vector<std::string> accepted;
    accepted.reserve(nodeIds.size());
    for (const auto& nodeId : nodeIds)
    {
        if (directory.groups.erase(nodeId) > 0)
        {
            accepted.push_back(nodeId);
        }
    }
    return accepted;
}

model::CameraEntryArray CameraDirectoryModel::addCamerasInMemory(DirectoryState& directory, const model::CameraEntryArray& cameras)
{
    model::CameraEntryArray accepted;
    accepted.reserve(cameras.size());
    for (const auto& entry : cameras)
    {
        if (!entry)
        {
            continue;
        }
        const std::string nodeId = entry->getNodeId();
        if (nodeId.empty() || directory.cameras.find(nodeId) != directory.cameras.end())
        {
            continue;
        }
        auto impl = std::make_shared<model::CameraEntryImpl>(
            nodeId, entry->getDisplayName(), entry->getNodeStatus(), entry->getSource());
        directory.cameras.emplace(nodeId, impl);
        accepted.push_back(impl);
    }
    return accepted;
}

model::CameraEntryArray CameraDirectoryModel::updateCamerasInMemory(DirectoryState& directory, const model::CameraEntryArray& cameras)
{
    model::CameraEntryArray accepted;
    accepted.reserve(cameras.size());
    for (const auto& entry : cameras)
    {
        if (!entry)
        {
            continue;
        }
        auto it = directory.cameras.find(entry->getNodeId());
        if (it == directory.cameras.end())
        {
            continue;
        }
        it->second->setDisplayName(entry->getDisplayName());
        it->second->setNodeStatus(entry->getNodeStatus());
        it->second->setSource(entry->getSource());
        accepted.push_back(it->second);
    }
    return accepted;
}

std::vector<std::string> CameraDirectoryModel::removeCamerasInMemory(DirectoryState& directory, const std::vector<std::string>& nodeIds)
{
    std::vector<std::string> accepted;
    accepted.reserve(nodeIds.size());
    for (const auto& nodeId : nodeIds)
    {
        if (directory.cameras.erase(nodeId) > 0)
        {
            accepted.push_back(nodeId);
        }
    }
    return accepted;
}

model::CameraDirectoryRelationArray CameraDirectoryModel::addCameraRelationsInMemory(DirectoryState& directory, const model::CameraDirectoryRelationArray& relations)
{
    model::CameraDirectoryRelationArray accepted;
    accepted.reserve(relations.size());
    for (const auto& relation : relations)
    {
        if (!relation)
        {
            continue;
        }
        const std::string parentId = relation->getParentId();
        const std::string childId  = relation->getChildId();
        if (parentId.empty() || childId.empty())
        {
            continue;
        }
        // Caller may leave the relationId empty for a brand-new row; we mint a UUID
        // here so that every persisted relation has a stable surrogate key.
        std::string relationId = relation->getRelationId();
        if (relationId.empty())
        {
            relationId = ucf::utilities::UUIDUtils::generateUUID();
        }
        if (directory.relations.find(relationId) != directory.relations.end())
        {
            continue;
        }
        auto impl = std::make_shared<model::CameraDirectoryRelationImpl>(
            relationId, parentId, childId, relation->getRelationType());
        directory.relations.emplace(relationId, impl);
        accepted.push_back(impl);
    }
    return accepted;
}

model::CameraDirectoryRelationArray CameraDirectoryModel::updateCameraRelationsInMemory(DirectoryState& directory, const model::CameraDirectoryRelationArray& relations)
{
    // Identify each row by its relationId; mutable fields are parentId and relationType.
    model::CameraDirectoryRelationArray accepted;
    accepted.reserve(relations.size());
    for (const auto& relation : relations)
    {
        if (!relation)
        {
            continue;
        }
        const std::string relationId = relation->getRelationId();
        if (relationId.empty())
        {
            continue;
        }
        auto it = directory.relations.find(relationId);
        if (it == directory.relations.end())
        {
            continue;
        }
        it->second->setParentId(relation->getParentId());
        it->second->setRelationType(relation->getRelationType());
        accepted.push_back(it->second);
    }
    return accepted;
}

std::vector<std::string> CameraDirectoryModel::removeCameraRelationsInMemory(DirectoryState& directory, const std::vector<std::string>& relationIds)
{
    std::vector<std::string> accepted;
    accepted.reserve(relationIds.size());
    for (const auto& relationId : relationIds)
    {
        if (directory.relations.erase(relationId) > 0)
        {
            accepted.push_back(relationId);
        }
    }
    return accepted;
}

// ===== Public write: memory first, then persist =====

model::CameraGroupArray CameraDirectoryModel::addCameraGroups(const std::string& userId, const std::string& dbId, const model::CameraGroupArray& groups)
{
    std::scoped_lock lock(mMutex);
    auto accepted = addCameraGroupsInMemory(mDirectories[userId], groups);
    if (!accepted.empty())
    {
        mCameraDirectoryDBAccess->insertCameraGroups(dbId, accepted);
    }
    return accepted;
}

model::CameraGroupArray CameraDirectoryModel::updateCameraGroups(const std::string& userId, const std::string& dbId, const model::CameraGroupArray& groups)
{
    std::scoped_lock lock(mMutex);
    auto accepted = updateCameraGroupsInMemory(mDirectories[userId], groups);
    for (const auto& g : accepted)
    {
        mCameraDirectoryDBAccess->updateCameraGroup(dbId, g);
    }
    return accepted;
}

std::vector<std::string> CameraDirectoryModel::removeCameraGroups(const std::string& userId, const std::string& dbId, const std::vector<std::string>& nodeIds)
{
    std::scoped_lock lock(mMutex);
    auto accepted = removeCameraGroupsInMemory(mDirectories[userId], nodeIds);
    for (const auto& nodeId : accepted)
    {
        mCameraDirectoryDBAccess->deleteCameraGroup(dbId, nodeId);
    }
    return accepted;
}

model::CameraEntryArray CameraDirectoryModel::addCameras(const std::string& userId, const std::string& dbId, const model::CameraEntryArray& cameras)
{
    std::scoped_lock lock(mMutex);
    auto accepted = addCamerasInMemory(mDirectories[userId], cameras);
    if (!accepted.empty())
    {
        mCameraDirectoryDBAccess->insertCameras(dbId, accepted);
    }
    return accepted;
}

model::CameraEntryArray CameraDirectoryModel::updateCameras(const std::string& userId, const std::string& dbId, const model::CameraEntryArray& cameras)
{
    std::scoped_lock lock(mMutex);
    auto accepted = updateCamerasInMemory(mDirectories[userId], cameras);
    for (const auto& e : accepted)
    {
        mCameraDirectoryDBAccess->updateCamera(dbId, e);
    }
    return accepted;
}

std::vector<std::string> CameraDirectoryModel::removeCameras(const std::string& userId, const std::string& dbId, const std::vector<std::string>& nodeIds)
{
    std::scoped_lock lock(mMutex);
    auto accepted = removeCamerasInMemory(mDirectories[userId], nodeIds);
    for (const auto& nodeId : accepted)
    {
        mCameraDirectoryDBAccess->deleteCamera(dbId, nodeId);
    }
    return accepted;
}

model::CameraDirectoryRelationArray CameraDirectoryModel::addCameraRelations(const std::string& userId, const std::string& dbId, const model::CameraDirectoryRelationArray& relations)
{
    std::scoped_lock lock(mMutex);
    auto accepted = addCameraRelationsInMemory(mDirectories[userId], relations);
    if (!accepted.empty())
    {
        mCameraDirectoryDBAccess->insertCameraRelations(dbId, accepted);
    }
    return accepted;
}

model::CameraDirectoryRelationArray CameraDirectoryModel::updateCameraRelations(const std::string& userId, const std::string& dbId, const model::CameraDirectoryRelationArray& relations)
{
    std::scoped_lock lock(mMutex);
    auto accepted = updateCameraRelationsInMemory(mDirectories[userId], relations);
    for (const auto& r : accepted)
    {
        mCameraDirectoryDBAccess->updateCameraRelation(dbId, r);
    }
    return accepted;
}

std::vector<std::string> CameraDirectoryModel::removeCameraRelations(const std::string& userId, const std::string& dbId, const std::vector<std::string>& relationIds)
{
    std::scoped_lock lock(mMutex);
    auto accepted = removeCameraRelationsInMemory(mDirectories[userId], relationIds);
    for (const auto& relationId : accepted)
    {
        mCameraDirectoryDBAccess->deleteCameraRelation(dbId, relationId);
    }
    return accepted;
}

// ===== Directory load =====

void CameraDirectoryModel::loadCameraDirectory(const std::string& dbId, LoadCallback callback) const
{
    struct PendingLoad
    {
        LoadedDirectory data;
        std::atomic<int> remaining{3};
    };
    const auto pending = std::make_shared<PendingLoad>();
    const auto onChunkDone = [pending, callback = std::move(callback)] {
        if (pending->remaining.fetch_sub(1) == 1)
        {
            callback(pending->data);
        }
    };

    mCameraDirectoryDBAccess->loadCameraGroups(dbId,
        [pending, onChunkDone](const model::CameraGroupArray& groups)
        {
            pending->data.groups = groups;
            onChunkDone();
        });
    mCameraDirectoryDBAccess->loadCameras(dbId,
        [pending, onChunkDone](const model::CameraEntryArray& cameras)
        {
            pending->data.cameras = cameras;
            onChunkDone();
        });
    mCameraDirectoryDBAccess->loadCameraRelations(dbId,
        [pending, onChunkDone](const model::CameraDirectoryRelationArray& relations)
        {
            pending->data.relations = relations;
            onChunkDone();
        });
}

void CameraDirectoryModel::mergeLoadedDirectory(const std::string& userId, const LoadedDirectory& loaded)
{
    std::scoped_lock lock(mMutex);
    auto& directory = mDirectories[userId];
    addCameraGroupsInMemory(directory, loaded.groups);
    addCamerasInMemory(directory, loaded.cameras);
    addCameraRelationsInMemory(directory, loaded.relations);
}

void CameraDirectoryModel::eraseDirectory(const std::string& userId)
{
    std::scoped_lock lock(mMutex);
    mDirectories.erase(userId);
}

} // namespace ucf::service
