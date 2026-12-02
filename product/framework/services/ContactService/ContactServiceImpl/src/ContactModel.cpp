#include "ContactModel.h"

#include <atomic>
#include <utility>

#include <ucf/utilities/UUIDUtils/UUIDUtils.h>

#include "ContactDBAccess.h"
#include "ContactServiceLogger.h"

namespace ucf::service {

ContactModel::ContactModel(ucf::framework::ICoreFrameworkWPtr coreFramework)
    : mContactDBAccess(std::make_unique<ContactDBAccess>(coreFramework))
{
}

ContactModel::~ContactModel() = default;

// ===== Read =====

model::PersonContactArray ContactModel::getPersonContacts(const std::string& userId) const
{
    model::PersonContactArray result;
    const auto* directory = findDirectory(userId);
    if (!directory)
    {
        return {};
    }
    result.reserve(directory->personContacts.size());
    for (const auto& [_, p] : directory->personContacts)
    {
        result.push_back(p);
    }
    return result;
}

model::GroupContactArray ContactModel::getGroupContacts(
    const std::string& userId,
    std::optional<model::IGroupContact::GroupType> groupType) const
{
    model::GroupContactArray result;
    const auto* directory = findDirectory(userId);
    if (!directory)
    {
        return {};
    }
    result.reserve(directory->groupContacts.size());
    for (const auto& [_, g] : directory->groupContacts)
    {
        if (groupType.has_value() && g->getGroupType() != *groupType)
        {
            continue;
        }
        result.push_back(g);
    }
    return result;
}

model::ContactRelationArray ContactModel::getContactRelations(
    const std::string& userId,
    std::optional<model::IContactRelation::RelationType> relationType) const
{
    model::ContactRelationArray result;
    const auto* directory = findDirectory(userId);
    if (!directory)
    {
        return {};
    }
    result.reserve(directory->contactRelations.size());
    for (const auto& [_, r] : directory->contactRelations)
    {
        if (relationType.has_value() && r->getRelationType() != *relationType)
        {
            continue;
        }
        result.push_back(r);
    }
    return result;
}

model::IPersonContactPtr ContactModel::getPersonContact(const std::string& userId, const std::string& contactId) const
{
    const auto* directory = findDirectory(userId);
    if (!directory)
    {
        return {};
    }
    auto it = directory->personContacts.find(contactId);
    if (it == directory->personContacts.end())
    {
        return nullptr;
    }
    return it->second;
}

model::IGroupContactPtr ContactModel::getGroupContact(const std::string& userId, const std::string& contactId) const
{
    const auto* directory = findDirectory(userId);
    if (!directory)
    {
        return {};
    }
    auto it = directory->groupContacts.find(contactId);
    if (it == directory->groupContacts.end())
    {
        return nullptr;
    }
    return it->second;
}

// ===== Memory primitives =====

model::PersonContactArray ContactModel::addPersonContactsInMemory(DirectoryState& directory, const model::PersonContactArray& persons)
{
    model::PersonContactArray accepted;
    accepted.reserve(persons.size());
    for (const auto& p : persons)
    {
        if (!p)
        {
            continue;
        }
        const std::string contactId = p->getContactId();
        if (contactId.empty() || directory.personContacts.find(contactId) != directory.personContacts.end())
        {
            continue;
        }
        auto impl = std::make_shared<model::PersonContact>(contactId);
        impl->setPersonName(p->getPersonName());
        impl->setFirstName(p->getFirstName());
        impl->setLastName(p->getLastName());
        impl->setGender(p->getGender());
        impl->setPhone(p->getPhone());
        impl->setEmail(p->getEmail());
        impl->setContactStatus(p->getContactStatus());
        directory.personContacts.emplace(contactId, impl);
        accepted.push_back(impl);
    }
    return accepted;
}

model::PersonContactArray ContactModel::updatePersonContactsInMemory(DirectoryState& directory, const model::PersonContactArray& persons)
{
    model::PersonContactArray accepted;
    accepted.reserve(persons.size());
    for (const auto& p : persons)
    {
        if (!p)
        {
            continue;
        }
        auto it = directory.personContacts.find(p->getContactId());
        if (it == directory.personContacts.end())
        {
            continue;
        }
        it->second->setPersonName(p->getPersonName());
        it->second->setFirstName(p->getFirstName());
        it->second->setLastName(p->getLastName());
        it->second->setGender(p->getGender());
        it->second->setPhone(p->getPhone());
        it->second->setEmail(p->getEmail());
        it->second->setContactStatus(p->getContactStatus());
        accepted.push_back(it->second);
    }
    return accepted;
}

std::vector<std::string> ContactModel::removePersonContactsInMemory(DirectoryState& directory, const std::vector<std::string>& contactIds)
{
    std::vector<std::string> accepted;
    accepted.reserve(contactIds.size());
    for (const auto& id : contactIds)
    {
        if (directory.personContacts.erase(id) > 0)
        {
            accepted.push_back(id);
        }
    }
    return accepted;
}

model::GroupContactArray ContactModel::addGroupContactsInMemory(DirectoryState& directory, const model::GroupContactArray& groups)
{
    model::GroupContactArray accepted;
    accepted.reserve(groups.size());
    for (const auto& g : groups)
    {
        if (!g)
        {
            continue;
        }
        const std::string contactId = g->getContactId();
        if (contactId.empty() || directory.groupContacts.find(contactId) != directory.groupContacts.end())
        {
            continue;
        }
        // CTI: build the concrete subclass matching g->getGroupType(), then copy
        // typed sub-fields when the caller passed in a typed interface.
        model::GroupContactPtr impl;
        switch (g->getGroupType())
        {
        case model::IGroupContact::GroupType::Department:
            impl = std::make_shared<model::DepartmentGroupContact>(contactId);
            break;
        case model::IGroupContact::GroupType::Team:
            impl = std::make_shared<model::TeamGroupContact>(contactId);
            break;
        case model::IGroupContact::GroupType::Folder:
            impl = std::make_shared<model::FolderGroupContact>(contactId);
            break;
        default:
            impl = std::make_shared<model::GroupContact>(contactId);
            impl->setGroupType(g->getGroupType());
            break;
        }
        impl->setGroupName(g->getGroupName());
        impl->setContactStatus(g->getContactStatus());
        if (auto srcDept = std::dynamic_pointer_cast<model::IDepartmentGroup>(g))
        {
            if (auto dstDept = std::dynamic_pointer_cast<model::DepartmentGroupContact>(impl))
            {
                dstDept->setManagerId(srcDept->getManagerId());
                dstDept->setHeadcount(srcDept->getHeadcount());
            }
        }
        else if (auto srcTeam = std::dynamic_pointer_cast<model::ITeamGroup>(g))
        {
            if (auto dstTeam = std::dynamic_pointer_cast<model::TeamGroupContact>(impl))
            {
                dstTeam->setTeamLeadId(srcTeam->getTeamLeadId());
                dstTeam->setMission(srcTeam->getMission());
            }
        }
        directory.groupContacts.emplace(contactId, impl);
        accepted.push_back(impl);
    }
    return accepted;
}

model::GroupContactArray ContactModel::updateGroupContactsInMemory(DirectoryState& directory, const model::GroupContactArray& groups)
{
    model::GroupContactArray accepted;
    accepted.reserve(groups.size());
    for (const auto& g : groups)
    {
        if (!g)
        {
            continue;
        }
        auto it = directory.groupContacts.find(g->getContactId());
        if (it == directory.groupContacts.end())
        {
            continue;
        }
        // We don't support changing GroupType on update (would require swapping the
        // concrete subclass + migrating between sub-tables); skip those silently.
        if (it->second->getGroupType() != g->getGroupType())
        {
            SERVICE_LOG_WARN("updateGroupContactsInMemory: GroupType change not supported, contactId=" << g->getContactId());
            continue;
        }
        it->second->setGroupName(g->getGroupName());
        it->second->setContactStatus(g->getContactStatus());
        if (auto srcDept = std::dynamic_pointer_cast<model::IDepartmentGroup>(g))
        {
            if (auto dstDept = std::dynamic_pointer_cast<model::DepartmentGroupContact>(it->second))
            {
                dstDept->setManagerId(srcDept->getManagerId());
                dstDept->setHeadcount(srcDept->getHeadcount());
            }
        }
        else if (auto srcTeam = std::dynamic_pointer_cast<model::ITeamGroup>(g))
        {
            if (auto dstTeam = std::dynamic_pointer_cast<model::TeamGroupContact>(it->second))
            {
                dstTeam->setTeamLeadId(srcTeam->getTeamLeadId());
                dstTeam->setMission(srcTeam->getMission());
            }
        }
        accepted.push_back(it->second);
    }
    return accepted;
}

std::vector<std::string> ContactModel::removeGroupContactsInMemory(DirectoryState& directory, const std::vector<std::string>& contactIds)
{
    std::vector<std::string> accepted;
    accepted.reserve(contactIds.size());
    for (const auto& id : contactIds)
    {
        if (directory.groupContacts.erase(id) > 0)
        {
            accepted.push_back(id);
        }
    }
    return accepted;
}

model::ContactRelationArray ContactModel::addContactRelationsInMemory(DirectoryState& directory, const model::ContactRelationArray& relations)
{
    model::ContactRelationArray accepted;
    accepted.reserve(relations.size());
    for (const auto& r : relations)
    {
        if (!r)
        {
            continue;
        }
        const std::string childId  = r->getChildId();
        const std::string parentId = r->getParentId();
        const auto        type     = r->getRelationType();
        if (childId.empty())
        {
            continue;
        }
        // Caller may leave the id empty for a brand-new row; we mint one here so that
        // every persisted relation has a stable surrogate key.
        std::string relationId = r->getRelationId();
        if (relationId.empty())
        {
            relationId = ucf::utilities::UUIDUtils::generateUUID();
        }
        if (directory.contactRelations.find(relationId) != directory.contactRelations.end())
        {
            continue;
        }
        auto impl = std::make_shared<model::ContactRelation>(relationId, childId, parentId);
        impl->setRelationType(type);
        directory.contactRelations.emplace(relationId, impl);
        accepted.push_back(impl);
    }
    return accepted;
}

model::ContactRelationArray ContactModel::updateContactRelationsInMemory(DirectoryState& directory, const model::ContactRelationArray& relations)
{
    // Identify each row by its relationId; mutable fields are parentId and relationType
    // (a "move" ⇒ change parentId; a "reclassify" ⇒ change type). Rows whose id is empty
    // or unknown are silently skipped — the caller likely meant to add(), not update().
    model::ContactRelationArray accepted;
    accepted.reserve(relations.size());
    for (const auto& r : relations)
    {
        if (!r) continue;
        const std::string relationId = r->getRelationId();
        if (relationId.empty()) continue;
        auto it = directory.contactRelations.find(relationId);
        if (it == directory.contactRelations.end()) continue;
        it->second->setParentId(r->getParentId());
        it->second->setRelationType(r->getRelationType());
        accepted.push_back(it->second);
    }
    return accepted;
}

std::vector<std::string> ContactModel::removeContactRelationsInMemory(DirectoryState& directory, const std::vector<std::string>& relationIds)
{
    std::vector<std::string> accepted;
    accepted.reserve(relationIds.size());
    for (const auto& id : relationIds)
    {
        if (directory.contactRelations.erase(id) > 0)
        {
            accepted.push_back(id);
        }
    }
    return accepted;
}

// ===== Public write: memory first, then persist =====

model::PersonContactArray ContactModel::addPersonContacts(
    const std::string& userId, const std::string& dbId, const model::PersonContactArray& persons,
    std::vector<ContactWriteFailure>& failures)
{
    auto& directory = mUserDirectories[userId];
    auto accepted = addPersonContactsInMemory(directory, persons);
    if (!accepted.empty())
    {
        const auto error = mContactDBAccess->insertPersonContacts(dbId, accepted);
        if (error != ContactWriteError::None)
        {
            directory.persistenceFailed = true;
            std::vector<std::string> ids;
            ids.reserve(accepted.size());
            for (const auto& person : accepted)
            {
                ids.push_back(person->getContactId());
            }
            failures.push_back({ContactWriteTarget::Person, ContactWriteAction::Add, std::move(ids), error});
        }
    }
    return accepted;
}

model::PersonContactArray ContactModel::updatePersonContacts(
    const std::string& userId, const std::string& dbId, const model::PersonContactArray& persons,
    std::vector<ContactWriteFailure>& failures)
{
    auto& directory = mUserDirectories[userId];
    auto accepted = updatePersonContactsInMemory(directory, persons);
    for (const auto& p : accepted)
    {
        const auto error = mContactDBAccess->updatePersonContact(dbId, p);
        if (error != ContactWriteError::None)
        {
            failures.push_back({ContactWriteTarget::Person, ContactWriteAction::Update, {p->getContactId()}, error});
        }
    }
    directory.persistenceFailed |= !failures.empty();
    return accepted;
}

std::vector<std::string> ContactModel::removePersonContacts(
    const std::string& userId, const std::string& dbId, const std::vector<std::string>& contactIds,
    std::vector<ContactWriteFailure>& failures)
{
    auto& directory = mUserDirectories[userId];
    auto accepted = removePersonContactsInMemory(directory, contactIds);
    for (const auto& id : accepted)
    {
        const auto error = mContactDBAccess->deletePersonContact(dbId, id);
        if (error != ContactWriteError::None)
        {
            failures.push_back({ContactWriteTarget::Person, ContactWriteAction::Remove, {id}, error});
        }
    }
    directory.persistenceFailed |= !failures.empty();
    return accepted;
}

model::GroupContactArray ContactModel::addGroupContacts(
    const std::string& userId, const std::string& dbId, const model::GroupContactArray& groups,
    std::vector<ContactWriteFailure>& failures)
{
    auto& directory = mUserDirectories[userId];
    auto accepted = addGroupContactsInMemory(directory, groups);
    if (!accepted.empty())
    {
        const auto error = mContactDBAccess->insertGroupContacts(dbId, accepted);
        if (error != ContactWriteError::None)
        {
            directory.persistenceFailed = true;
            std::vector<std::string> ids;
            ids.reserve(accepted.size());
            for (const auto& group : accepted)
            {
                ids.push_back(group->getContactId());
            }
            failures.push_back({ContactWriteTarget::Group, ContactWriteAction::Add, std::move(ids), error});
        }
    }
    return accepted;
}

model::GroupContactArray ContactModel::updateGroupContacts(
    const std::string& userId, const std::string& dbId, const model::GroupContactArray& groups,
    std::vector<ContactWriteFailure>& failures)
{
    auto& directory = mUserDirectories[userId];
    auto accepted = updateGroupContactsInMemory(directory, groups);
    for (const auto& g : accepted)
    {
        const auto error = mContactDBAccess->updateGroupContact(dbId, g);
        if (error != ContactWriteError::None)
        {
            failures.push_back({ContactWriteTarget::Group, ContactWriteAction::Update, {g->getContactId()}, error});
        }
    }
    directory.persistenceFailed |= !failures.empty();
    return accepted;
}

std::vector<std::string> ContactModel::removeGroupContacts(
    const std::string& userId, const std::string& dbId, const std::vector<std::string>& contactIds,
    std::vector<ContactWriteFailure>& failures)
{
    auto& directory = mUserDirectories[userId];
    auto accepted = removeGroupContactsInMemory(directory, contactIds);
    for (const auto& id : accepted)
    {
        const auto error = mContactDBAccess->deleteGroupContact(dbId, id);
        if (error != ContactWriteError::None)
        {
            failures.push_back({ContactWriteTarget::Group, ContactWriteAction::Remove, {id}, error});
        }
    }
    directory.persistenceFailed |= !failures.empty();
    return accepted;
}

model::ContactRelationArray ContactModel::addContactRelations(
    const std::string& userId, const std::string& dbId, const model::ContactRelationArray& relations,
    std::vector<ContactWriteFailure>& failures)
{
    auto& directory = mUserDirectories[userId];
    auto accepted = addContactRelationsInMemory(directory, relations);
    if (!accepted.empty())
    {
        const auto error = mContactDBAccess->insertContactRelations(dbId, accepted);
        if (error != ContactWriteError::None)
        {
            directory.persistenceFailed = true;
            std::vector<std::string> ids;
            ids.reserve(accepted.size());
            for (const auto& relation : accepted)
            {
                ids.push_back(relation->getRelationId());
            }
            failures.push_back({ContactWriteTarget::Relation, ContactWriteAction::Add, std::move(ids), error});
        }
    }
    return accepted;
}

model::ContactRelationArray ContactModel::updateContactRelations(
    const std::string& userId, const std::string& dbId, const model::ContactRelationArray& relations,
    std::vector<ContactWriteFailure>& failures)
{
    auto& directory = mUserDirectories[userId];
    auto accepted = updateContactRelationsInMemory(directory, relations);
    for (const auto& r : accepted)
    {
        const auto error = mContactDBAccess->updateContactRelation(dbId, r);
        if (error != ContactWriteError::None)
        {
            failures.push_back({ContactWriteTarget::Relation, ContactWriteAction::Update, {r->getRelationId()}, error});
        }
    }
    directory.persistenceFailed |= !failures.empty();
    return accepted;
}

std::vector<std::string> ContactModel::removeContactRelations(
    const std::string& userId, const std::string& dbId, const std::vector<std::string>& relationIds,
    std::vector<ContactWriteFailure>& failures)
{
    auto& directory = mUserDirectories[userId];
    auto accepted = removeContactRelationsInMemory(directory, relationIds);
    for (const auto& id : accepted)
    {
        const auto error = mContactDBAccess->deleteContactRelation(dbId, id);
        if (error != ContactWriteError::None)
        {
            failures.push_back({ContactWriteTarget::Relation, ContactWriteAction::Remove, {id}, error});
        }
    }
    directory.persistenceFailed |= !failures.empty();
    return accepted;
}

// ===== Directory data =====

const ContactModel::DirectoryState* ContactModel::findDirectory(const std::string& userId) const
{
    const auto it = mUserDirectories.find(userId);
    return it == mUserDirectories.end() ? nullptr : &it->second;
}

void ContactModel::prepareDirectory(const std::string& userId, const std::string& dbId)
{
    auto& directory = mUserDirectories[userId];
    if (!directory.dbId.empty() && directory.dbId != dbId)
    {
        directory = {};
    }
    directory.dbId = dbId;
    if (directory.loadStage == LoadStage::Ready)
    {
        directory.loadStage = LoadStage::Cached;
    }
}

void ContactModel::releaseDirectory(const std::string& userId)
{
    const auto* directory = findDirectory(userId);
    if (directory && (directory->persistenceFailed ||
        (directory->loadStage != LoadStage::Ready && directory->loadStage != LoadStage::Cached)))
    {
        mUserDirectories.erase(userId);
    }
}

ContactModel::LoadAction ContactModel::beginLoad(const std::string& userId)
{
    auto& directory = mUserDirectories.at(userId);
    if (directory.loadStage == LoadStage::Cached)
    {
        directory.loadStage = LoadStage::Ready;
        return LoadAction::Cached;
    }
    if (directory.loadStage == LoadStage::DbBound)
    {
        directory.loadStage = LoadStage::Loading;
        return LoadAction::Read;
    }
    return LoadAction::None;
}

void ContactModel::loadDirectoryRows(const std::string& dbId, std::function<void(DirectoryRows)> completed) const
{
    struct LoadContext
    {
        DirectoryRows rows;
        std::atomic<int> remaining{3};
    };
    auto context = std::make_shared<LoadContext>();
    const auto done = [context, completed = std::move(completed)] {
        if (context->remaining.fetch_sub(1) == 1)
        {
            completed(std::move(context->rows));
        }
    };
    mContactDBAccess->loadPersonContacts(dbId, [context, done](const model::PersonContactArray& persons) {
        context->rows.persons = persons;
        done();
    });
    mContactDBAccess->loadGroupContacts(dbId, [context, done](const model::GroupContactArray& groups) {
        context->rows.groups = groups;
        done();
    });
    mContactDBAccess->loadContactRelations(dbId, [context, done](const model::ContactRelationArray& relations) {
        context->rows.relations = relations;
        done();
    });
}

void ContactModel::applyDirectoryRows(const std::string& userId, const DirectoryRows& rows)
{
    auto& directory = mUserDirectories.at(userId);
    addPersonContactsInMemory(directory, rows.persons);
    addGroupContactsInMemory(directory, rows.groups);
    addContactRelationsInMemory(directory, rows.relations);
    directory.loadStage = LoadStage::Ready;
}

bool ContactModel::isContactDirectoryReady(const std::string& userId) const
{
    const auto* directory = findDirectory(userId);
    return directory && directory->loadStage == LoadStage::Ready;
}

} // namespace ucf::service
