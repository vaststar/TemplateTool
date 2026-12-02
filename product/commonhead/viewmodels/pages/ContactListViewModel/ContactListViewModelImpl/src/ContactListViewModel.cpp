#include "ContactListViewModel.h"
#include "LoggerDefine.h"

#include <mutex>
#include <ucf/services/ContactService/IContactService.h>
#include <ucf/services/ContactService/IContactEntities.h>
#include <ucf/utilities/UUIDUtils/UUIDUtils.h>

#include <commonhead/CommonHeadFramework/ICommonHeadFramework.h>
#include <commonhead/ServiceLocator/IServiceLocator.h>
#include <commonhead/viewmodels/ContactListViewModel/ContactListViewModelCreator.h>

#include "ContactListModel.h"
#include "ContactListViewModelUtils.h"


namespace commonHead::viewModels {

namespace impl {

std::shared_ptr<IContactListViewModel>
createContactListViewModel(commonHead::ICommonHeadFrameworkWptr commonHeadFramework)
{
    return std::make_shared<ContactListViewModel>(commonHeadFramework);
}

} // namespace impl

ContactListViewModel::ContactListViewModel(commonHead::ICommonHeadFrameworkWptr commonHeadFramework)
    : IContactListViewModel(commonHeadFramework)
{
    CONTACT_LIST_VIEW_MODEL_LOG_DEBUG("ContactListViewModel constructed, address: " << this);
}

ContactListViewModel::~ContactListViewModel()
{
    CONTACT_LIST_VIEW_MODEL_LOG_DEBUG("ContactListViewModel destroying, address: " << this);
}

std::string ContactListViewModel::getViewModelName() const
{
    return "ContactListViewModel";
}

model::RelationType ContactListViewModel::getRelationType() const
{
    return mInterestedRelationType;
}

void ContactListViewModel::setRelationType(model::RelationType type)
{
    if (mInterestedRelationType == type)
    {
        return;
    }
    CONTACT_LIST_VIEW_MODEL_LOG_DEBUG("setRelationType from " << static_cast<int>(mInterestedRelationType)
                         << " to " << static_cast<int>(type));
    mInterestedRelationType = type;

    if (auto service = lockService(); service && service->isContactDirectoryReady())
    {
        rebuildTreeFromService();
        fireNotification(&IContactListViewModelCallback::onContactDirectoryReady);
    }
}

ucf::service::model::IContactRelation::RelationType ContactListViewModel::serviceRelationType() const
{
    return utils::toServiceRelationType(mInterestedRelationType);
}

std::shared_ptr<model::ContactTree> ContactListViewModel::snapshotTree() const
{
    std::scoped_lock lk(mTreeMutex);
    return mTree;
}

model::ContactTreeNodePtr ContactListViewModel::findNode(const std::shared_ptr<model::ContactTree>& tree,
                                                         const std::string& id) const
{
    if (!tree)
    {
        return nullptr;
    }
    return std::static_pointer_cast<model::IContactTree>(tree)->findNodeById(id);
}

std::optional<ucf::service::model::GroupContactArray>
ContactListViewModel::filterGroupsForSlice(const ucf::service::model::GroupContactArray& groups) const
{
    const auto groupType = utils::groupTypeFor(mInterestedRelationType);
    if (!groupType.has_value())
    {
        return std::nullopt;
    }
    const auto wantedGroupType = utils::toServiceGroupType(*groupType);

    ucf::service::model::GroupContactArray filtered;
    filtered.reserve(groups.size());
    for (const auto& g : groups)
    {
        if (g && g->getGroupType() == wantedGroupType)
        {
            filtered.push_back(g);
        }
    }
    return filtered;
}

ucf::service::model::ContactRelationArray
ContactListViewModel::filterRelationsForSlice(const ucf::service::model::ContactRelationArray& relations) const
{
    const auto wanted = serviceRelationType();
    ucf::service::model::ContactRelationArray filtered;
    filtered.reserve(relations.size());
    for (const auto& r : relations)
    {
        if (r && r->getRelationType() == wanted)
        {
            filtered.push_back(r);
        }
    }
    return filtered;
}

void ContactListViewModel::init()
{
    auto service = lockService();
    if (!service)
    {
        CONTACT_LIST_VIEW_MODEL_LOG_ERROR("ContactListViewModel init: service not available");
        return;
    }
    // Register first so we do not miss change events between the isReady probe and the read.
    service->registerCallback(
        std::static_pointer_cast<ucf::service::IContactServiceCallback>(shared_from_this()));

    if (service->isContactDirectoryReady())
    {
        rebuildTreeFromService();
        fireNotification(&IContactListViewModelCallback::onContactDirectoryReady);
    }
}

std::shared_ptr<ucf::service::IContactService> ContactListViewModel::lockService() const
{
    if (auto framework = getCommonHeadFramework().lock())
    {
        if (auto locator = framework->getServiceLocator())
        {
            return locator->getContactService().lock();
        }
    }
    return nullptr;
}

void ContactListViewModel::rebuildTreeFromService()
{
    auto service = lockService();
    if (!service)
    {
        CONTACT_LIST_VIEW_MODEL_LOG_ERROR("rebuildTreeFromService skipped: service not available");
        return;
    }

    const auto relType   = serviceRelationType();
    const auto groupType = utils::groupTypeFor(mInterestedRelationType);

    std::vector<ucf::service::model::IContactPtr> allContacts;
    auto allPersonContacts = service->getPersonContactList();
    allContacts.insert(allContacts.end(), allPersonContacts.begin(), allPersonContacts.end());
    ucf::service::model::GroupContactArray allGroupContacts;
    if (groupType.has_value())
    {
        allGroupContacts = service->getGroupContactList(utils::toServiceGroupType(*groupType));
        allContacts.insert(allContacts.end(), allGroupContacts.begin(), allGroupContacts.end());
    }
    auto allRelations = service->getContactRelations(relType);
    CONTACT_LIST_VIEW_MODEL_LOG_DEBUG("rebuildTreeFromService, slice relType:" << static_cast<int>(relType)
                         << ", groupType:" << (groupType.has_value() ? static_cast<int>(*groupType) : -1)
                         << ", persons:" << allPersonContacts.size()
                         << ", groups:" << allGroupContacts.size()
                         << ", relations:" << allRelations.size());

    auto tree = std::make_shared<model::ContactTree>(allContacts, allRelations);
    {
        std::scoped_lock lk(mTreeMutex);
        mTree = std::move(tree);
    }
}

bool ContactListViewModel::ensureTreeBuilt()
{
    {
        std::scoped_lock lk(mTreeMutex);
        if (mTree)
        {
            return false;
        }
    }
    // Incremental event arrived before tree was built; rebuild full snapshot instead.
    CONTACT_LIST_VIEW_MODEL_LOG_DEBUG("ensureTreeBuilt: rebuilding full snapshot");
    rebuildTreeFromService();
    return true;
}

model::ContactTreePtr ContactListViewModel::getContactList() const
{
    std::scoped_lock lk(mTreeMutex);
    return std::static_pointer_cast<model::IContactTree>(mTree);
}

bool ContactListViewModel::isContactDirectoryReady() const
{
    std::scoped_lock lk(mTreeMutex);
    return static_cast<bool>(mTree);
}

void ContactListViewModel::selectContact(const std::string& contactId)
{
    // Fire-and-forget metrics hook; selection state lives in the UI.
    CONTACT_LIST_VIEW_MODEL_LOG_INFO("selectContact: contactId:" << (contactId.empty() ? "<cleared>" : contactId));
}

std::optional<model::ContactDetail> ContactListViewModel::getContactDetail(const std::string& contactId) const
{
    if (contactId.empty())
    {
        return std::nullopt;
    }
    auto service = lockService();
    if (!service)
    {
        CONTACT_LIST_VIEW_MODEL_LOG_ERROR("getContactDetail failed: service not available, id:" << contactId);
        return std::nullopt;
    }

    auto resolvePersonName = [&](const std::string& id) -> std::string {
        if (id.empty()) return {};
        if (auto p = service->getPersonContact(id))
        {
            return p->getPersonName();
        }
        return {};
    };

    if (auto person = service->getPersonContact(contactId))
    {
        model::ContactDetail d;
        d.id          = person->getContactId();
        d.displayName = person->getPersonName();
        d.type        = model::ContactNodeType::Person;
        d.status      = utils::toVMContactStatus(person->getContactStatus());
        d.person      = model::PersonContactDetail{
            person->getFirstName(),
            person->getLastName(),
            utils::toVMGender(person->getGender()),
            person->getPhone(),
            person->getEmail(),
        };
        return d;
    }

    if (auto group = service->getGroupContact(contactId))
    {
        model::ContactDetail d;
        d.id          = group->getContactId();
        d.displayName = group->getGroupName();
        d.type        = model::ContactNodeType::Group;
        d.groupType   = utils::toVMGroupType(group->getGroupType());
        d.status      = utils::toVMContactStatus(group->getContactStatus());

        // Concrete sub-types fill an extra optional. dynamic_pointer_cast is safe: each
        // typed sub-row is its own interface; missing sub-row simply leaves the optional
        // empty.
        if (auto dept = std::dynamic_pointer_cast<ucf::service::model::IDepartmentGroup>(group))
        {
            d.department = model::DepartmentGroupDetail{
                dept->getManagerId(),
                resolvePersonName(dept->getManagerId()),
                dept->getHeadcount(),
            };
        }
        else if (auto team = std::dynamic_pointer_cast<ucf::service::model::ITeamGroup>(group))
        {
            d.team = model::TeamGroupDetail{
                team->getTeamLeadId(),
                resolvePersonName(team->getTeamLeadId()),
                team->getMission(),
            };
        }
        return d;
    }

    CONTACT_LIST_VIEW_MODEL_LOG_WARN("getContactDetail: unknown contactId:" << contactId);
    return std::nullopt;
}

bool ContactListViewModel::canMoveContact(const std::string& childId,
                                          const std::string& newParentId) const
{
    if (childId.empty())
    {
        return false;
    }
    if (childId == newParentId)
    {
        return false;
    }

    std::shared_ptr<model::ContactTree> snapshot = snapshotTree();
    if (!snapshot)
    {
        return false;
    }

    auto childNode = findNode(snapshot, childId);
    if (!childNode)
    {
        return false;
    }

    auto curParent = childNode->getParent().lock();
    const std::string curParentId = curParent ? curParent->getNodeData().id : std::string{};
    if (curParentId == newParentId) // noop
    {
        return false;
    }

    if (!newParentId.empty())
    {
        auto parentNode = findNode(snapshot, newParentId);
        if (!parentNode)
        {
            return false;
        }
        // Only group nodes can hold children; a person can never be a parent.
        if (parentNode->getNodeData().type != model::ContactNodeType::Group)
        {
            return false;
        }
        if (utils::isAncestorOf(snapshot, childId, newParentId))
        {
            return false;
        }
    }
    return true;
}

void ContactListViewModel::moveContact(const std::string& childId,
                                       const std::string& newParentId)
{
    if (!canMoveContact(childId, newParentId))
    {
        CONTACT_LIST_VIEW_MODEL_LOG_WARN("moveContact rejected: childId=" << childId
                            << ", newParentId=" << (newParentId.empty() ? "<root>" : newParentId));
        return;
    }
    auto service = lockService();
    if (!service)
    {
        CONTACT_LIST_VIEW_MODEL_LOG_ERROR("moveContact failed: service not available");
        return;
    }

    // Service-level relation rows only exist when the parent is real (non-empty); the
    // VM tree attaches root-less nodes to a virtual empty-id root. Dispatch accordingly.
    std::string curParentId;
    {
        auto childNode = findNode(snapshotTree(), childId);
        if (auto curParent = childNode ? childNode->getParent().lock() : nullptr)
        {
            curParentId = curParent->getNodeData().id;
        }
    }

    CONTACT_LIST_VIEW_MODEL_LOG_INFO("moveContact: childId=" << childId
                        << ", from=" << (curParentId.empty() ? "<root>" : curParentId)
                        << ", to="   << (newParentId.empty() ? "<root>" : newParentId)
                        << ", relType=" << static_cast<int>(mInterestedRelationType));

    std::string existingRelationId;
    {
        std::scoped_lock lk(mTreeMutex);
        if (mTree)
        {
            existingRelationId = mTree->getRelationIdByChildId(childId);
        }
    }

    const auto relType = serviceRelationType();
    if (newParentId.empty())
    {
        if (!existingRelationId.empty())
        {
            service->removeContactRelations({existingRelationId});
        }
        else
        {
            CONTACT_LIST_VIEW_MODEL_LOG_WARN("moveContact: no existing relation to remove for childId=" << childId
                                << " with empty newParentId; this should not happen");
        }
    }
    else if (existingRelationId.empty())
    {
        // root -> B: no row yet, let the service mint a UUID.
        service->addContactRelations({
            std::make_shared<utils::VMContactRelation>(std::string{}, childId, newParentId, relType)
        });
    }
    else
    {
        service->updateContactRelations({
            std::make_shared<utils::VMContactRelation>(existingRelationId, childId, newParentId, relType)
        });
    }
}

// ===== Create / edit / delete =====

bool ContactListViewModel::canAddContact(const std::string& parentId, model::ContactNodeType type) const
{
    auto service = lockService();
    if (!service)
    {
        return false;
    }
    // A Group node can only be created in a slice that actually shows groups.
    if (type == model::ContactNodeType::Group && !utils::groupTypeFor(mInterestedRelationType).has_value())
    {
        return false;
    }
    // Root is always a valid parent.
    if (parentId.empty())
    {
        return true;
    }
    std::shared_ptr<model::ContactTree> snapshot = snapshotTree();
    if (!snapshot)
    {
        return false;
    }
    auto parentNode = findNode(snapshot, parentId);
    if (!parentNode)
    {
        return false;
    }
    // Only group nodes can hold children.
    return parentNode->getNodeData().type == model::ContactNodeType::Group;
}

std::string ContactListViewModel::addContact(const std::string& parentId,
                                             const model::ContactDetail& detail)
{
    if (detail.displayName.empty())
    {
        CONTACT_LIST_VIEW_MODEL_LOG_WARN("addContact rejected: displayName is empty");
        return {};
    }
    if (!canAddContact(parentId, detail.type))
    {
        CONTACT_LIST_VIEW_MODEL_LOG_WARN("addContact rejected: parentId=" << (parentId.empty() ? "<root>" : parentId)
                            << ", type=" << static_cast<int>(detail.type));
        return {};
    }
    auto service = lockService();
    if (!service)
    {
        CONTACT_LIST_VIEW_MODEL_LOG_ERROR("addContact failed: service not available");
        return {};
    }

    const std::string newId = ucf::utilities::UUIDUtils::generateUUID();
    CONTACT_LIST_VIEW_MODEL_LOG_INFO("addContact: id=" << newId << ", name=" << detail.displayName
                        << ", type=" << static_cast<int>(detail.type)
                        << ", parent=" << (parentId.empty() ? "<root>" : parentId));

    if (detail.type == model::ContactNodeType::Person)
    {
        const auto person = detail.person.value_or(model::PersonContactDetail{});
        service->addPersonContacts({
            std::make_shared<utils::VMPersonContact>(
                newId,
                detail.displayName,
                person.firstName,
                person.lastName,
                utils::toServiceGender(person.gender),
                person.phone,
                person.email,
                utils::toServiceContactStatus(detail.status))
        });
    }
    else
    {
        // Force the slice's group type so the new node is not filtered out of this view;
        // canAddContact has already guaranteed the slice carries a group type.
        const auto groupType = utils::groupTypeFor(mInterestedRelationType).value_or(detail.groupType);
        service->addGroupContacts({
            std::make_shared<utils::VMGroupContact>(
                newId,
                detail.displayName,
                utils::toServiceGroupType(groupType),
                utils::toServiceContactStatus(detail.status))
        });
    }

    // Attach to a real parent; root-level nodes carry no relation row.
    if (!parentId.empty())
    {
        service->addContactRelations({
            std::make_shared<utils::VMContactRelation>(std::string{}, newId, parentId, serviceRelationType())
        });
    }
    return newId;
}

void ContactListViewModel::updateContact(const model::ContactDetail& detail)
{
    if (detail.id.empty() || detail.displayName.empty())
    {
        CONTACT_LIST_VIEW_MODEL_LOG_WARN("updateContact rejected: id or displayName is empty");
        return;
    }
    auto service = lockService();
    if (!service)
    {
        CONTACT_LIST_VIEW_MODEL_LOG_ERROR("updateContact failed: service not available");
        return;
    }

    // Resolve the real entity type from the service. The caller cannot change a
    // person into a group, or change a group's concrete group type.
    if (auto existingPerson = service->getPersonContact(detail.id))
    {
        model::PersonContactDetail person{
            existingPerson->getFirstName(),
            existingPerson->getLastName(),
            utils::toVMGender(existingPerson->getGender()),
            existingPerson->getPhone(),
            existingPerson->getEmail(),
        };
        if (detail.person)
        {
            person = *detail.person;
        }

        CONTACT_LIST_VIEW_MODEL_LOG_INFO("updateContact: id=" << detail.id
                            << ", name=" << detail.displayName
                            << ", type=" << static_cast<int>(model::ContactNodeType::Person));
        service->updatePersonContacts({
            std::make_shared<utils::VMPersonContact>(
                detail.id,
                detail.displayName,
                person.firstName,
                person.lastName,
                utils::toServiceGender(person.gender),
                person.phone,
                person.email,
                utils::toServiceContactStatus(detail.status))
        });
        return;
    }

    if (auto existingGroup = service->getGroupContact(detail.id))
    {
        CONTACT_LIST_VIEW_MODEL_LOG_INFO("updateContact: id=" << detail.id
                            << ", name=" << detail.displayName
                            << ", type=" << static_cast<int>(model::ContactNodeType::Group));
        service->updateGroupContacts({
            std::make_shared<utils::VMGroupContact>(
                detail.id,
                detail.displayName,
                existingGroup->getGroupType(),
                utils::toServiceContactStatus(detail.status))
        });
        return;
    }

    CONTACT_LIST_VIEW_MODEL_LOG_WARN("updateContact rejected: unknown contactId=" << detail.id);
}

bool ContactListViewModel::canRemoveContact(const std::string& contactId) const
{
    if (contactId.empty())
    {
        return false;
    }
    std::scoped_lock lk(mTreeMutex);
    if (!mTree)
    {
        return false;
    }
    return std::static_pointer_cast<model::IContactTree>(mTree)->findNodeById(contactId) != nullptr;
}

void ContactListViewModel::removeContact(const std::string& contactId)
{
    if (!canRemoveContact(contactId))
    {
        CONTACT_LIST_VIEW_MODEL_LOG_WARN("removeContact rejected: contactId=" << contactId);
        return;
    }
    auto service = lockService();
    if (!service)
    {
        CONTACT_LIST_VIEW_MODEL_LOG_ERROR("removeContact failed: service not available");
        return;
    }

    std::shared_ptr<model::ContactTree> snapshot = snapshotTree();
    auto node = snapshot ? snapshot->findNodeById(contactId) : nullptr;
    if (!node)
    {
        return;
    }
    const bool isPerson = node->getNodeData().type == model::ContactNodeType::Person;

    // Gather the relation rows referencing this node: its own parent link plus the links
    // to each direct child (which the tree will fall back to the virtual root).
    std::vector<std::string> relationIds;
    if (auto ownRel = snapshot->getRelationIdByChildId(contactId); !ownRel.empty())
    {
        relationIds.push_back(ownRel);
    }
    const std::size_t childCount = node->getChildCount();
    for (std::size_t i = 0; i < childCount; ++i)
    {
        if (auto child = node->getChild(i))
        {
            if (auto rel = snapshot->getRelationIdByChildId(child->getNodeData().id); !rel.empty())
            {
                relationIds.push_back(rel);
            }
        }
    }

    CONTACT_LIST_VIEW_MODEL_LOG_INFO("removeContact: id=" << contactId << ", isPerson=" << isPerson
                        << ", relations=" << relationIds.size());

    // Detach relations first so children re-home to the virtual root, then drop the node.
    if (!relationIds.empty())
    {
        service->removeContactRelations(relationIds);
    }
    if (isPerson)
    {
        service->removePersonContacts({contactId});
    }
    else
    {
        service->removeGroupContacts({contactId});
    }
}

// ===== IContactServiceCallback: apply service delta, then forward to subscribers =====

void ContactListViewModel::onContactDirectoryReady()
{
    CONTACT_LIST_VIEW_MODEL_LOG_DEBUG("onContactDirectoryReady received from service, slice:" << static_cast<int>(mInterestedRelationType));
    rebuildTreeFromService();
    fireNotification(&IContactListViewModelCallback::onContactDirectoryReady);
}

void ContactListViewModel::onContactDirectoryInvalidated()
{
    {
        std::scoped_lock lock(mTreeMutex);
        mTree.reset();
    }
    fireNotification(&IContactListViewModelCallback::onContactDirectoryInvalidated);
}

void ContactListViewModel::onContactDirectoryLoadFailed(ucf::service::ContactDirectoryLoadError error)
{
    CONTACT_LIST_VIEW_MODEL_LOG_ERROR("onContactDirectoryLoadFailed received from service, slice:" << static_cast<int>(mInterestedRelationType)
                         << ", error:" << static_cast<int>(error));
    fireNotification(&IContactListViewModelCallback::onContactDirectoryLoadFailed, utils::toVMLoadError(error));
}

void ContactListViewModel::onContactWriteFailed(const ucf::service::ContactWriteFailure& failure)
{
    CONTACT_LIST_VIEW_MODEL_LOG_ERROR("onContactWriteFailed received from service, slice:" << static_cast<int>(mInterestedRelationType)
                         << ", target:" << static_cast<int>(failure.target)
                         << ", action:" << static_cast<int>(failure.action)
                         << ", count:" << failure.targetIds.size()
                         << ", error:" << static_cast<int>(failure.error));
    fireNotification(&IContactListViewModelCallback::onContactSaveFailed, utils::toVMSaveFailure(failure));
}

void ContactListViewModel::onPersonContactsAdded(const ucf::service::model::PersonContactArray& persons)
{
    auto vmNodes = utils::toVMNodeDatas(persons);
    CONTACT_LIST_VIEW_MODEL_LOG_DEBUG("onPersonContactsAdded slice:" << static_cast<int>(mInterestedRelationType)
                         << ", count:" << vmNodes.size());
    if (ensureTreeBuilt())
    {
        CONTACT_LIST_VIEW_MODEL_LOG_WARN("onPersonContactsAdded arrived before tree was built (count:" << vmNodes.size()
                            << "); fired onContactDirectoryReady instead of delta");
        fireNotification(&IContactListViewModelCallback::onContactDirectoryReady);
        return;
    }
    {
        std::scoped_lock lk(mTreeMutex);
        if (mTree)
        {
            mTree->addNodes(vmNodes);
        }
    }
    fireNotification(&IContactListViewModelCallback::onPersonContactsAdded, vmNodes);
}

void ContactListViewModel::onPersonContactsUpdated(const ucf::service::model::PersonContactArray& persons)
{
    auto vmNodes = utils::toVMNodeDatas(persons);
    CONTACT_LIST_VIEW_MODEL_LOG_DEBUG("onPersonContactsUpdated slice:" << static_cast<int>(mInterestedRelationType)
                         << ", count:" << vmNodes.size());
    if (ensureTreeBuilt())
    {
        CONTACT_LIST_VIEW_MODEL_LOG_WARN("onPersonContactsUpdated arrived before tree was built (count:" << vmNodes.size()
                            << "); fired onContactDirectoryReady instead of delta");
        fireNotification(&IContactListViewModelCallback::onContactDirectoryReady);
        return;
    }
    {
        std::scoped_lock lk(mTreeMutex);
        if (mTree)
        {
            mTree->updateNodes(vmNodes);
        }
    }
    fireNotification(&IContactListViewModelCallback::onPersonContactsUpdated, vmNodes);
}

void ContactListViewModel::onPersonContactsRemoved(const std::vector<std::string>& contactIds)
{
    CONTACT_LIST_VIEW_MODEL_LOG_DEBUG("onPersonContactsRemoved slice:" << static_cast<int>(mInterestedRelationType)
                         << ", count:" << contactIds.size());
    if (ensureTreeBuilt())
    {
        CONTACT_LIST_VIEW_MODEL_LOG_WARN("onPersonContactsRemoved arrived before tree was built (count:" << contactIds.size()
                            << "); fired onContactDirectoryReady instead of delta");
        fireNotification(&IContactListViewModelCallback::onContactDirectoryReady);
        return;
    }
    {
        std::scoped_lock lk(mTreeMutex);
        if (mTree)
        {
            mTree->removeNodes(contactIds);
        }
    }
    fireNotification(&IContactListViewModelCallback::onPersonContactsRemoved, contactIds);
}

void ContactListViewModel::onGroupContactsAdded(const ucf::service::model::GroupContactArray& groups)
{
    auto filteredOpt = filterGroupsForSlice(groups);
    if (!filteredOpt.has_value())
    {
        CONTACT_LIST_VIEW_MODEL_LOG_DEBUG("onGroupContactsAdded dropped (slice has no group type), slice:"
                             << static_cast<int>(mInterestedRelationType) << ", raw count:" << groups.size());
        return;
    }
    const auto& filtered = *filteredOpt;
    CONTACT_LIST_VIEW_MODEL_LOG_DEBUG("onGroupContactsAdded slice:" << static_cast<int>(mInterestedRelationType)
                         << ", raw:" << groups.size() << ", kept:" << filtered.size());
    if (filtered.empty())
    {
        return;
    }

    auto vmNodes = utils::toVMNodeDatas(filtered);
    if (ensureTreeBuilt())
    {
        CONTACT_LIST_VIEW_MODEL_LOG_WARN("onGroupContactsAdded arrived before tree was built (count:" << vmNodes.size()
                            << "); fired onContactDirectoryReady instead of delta");
        fireNotification(&IContactListViewModelCallback::onContactDirectoryReady);
        return;
    }
    {
        std::scoped_lock lk(mTreeMutex);
        if (mTree)
        {
            mTree->addNodes(vmNodes);
        }
    }
    fireNotification(&IContactListViewModelCallback::onGroupContactsAdded, vmNodes);
}

void ContactListViewModel::onGroupContactsUpdated(const ucf::service::model::GroupContactArray& groups)
{
    auto filteredOpt = filterGroupsForSlice(groups);
    if (!filteredOpt.has_value())
    {
        CONTACT_LIST_VIEW_MODEL_LOG_DEBUG("onGroupContactsUpdated dropped (slice has no group type), slice:"
                             << static_cast<int>(mInterestedRelationType) << ", raw count:" << groups.size());
        return;
    }
    const auto& filtered = *filteredOpt;
    CONTACT_LIST_VIEW_MODEL_LOG_DEBUG("onGroupContactsUpdated slice:" << static_cast<int>(mInterestedRelationType)
                         << ", raw:" << groups.size() << ", kept:" << filtered.size());
    if (filtered.empty())
    {
        return;
    }

    auto vmNodes = utils::toVMNodeDatas(filtered);
    if (ensureTreeBuilt())
    {
        CONTACT_LIST_VIEW_MODEL_LOG_WARN("onGroupContactsUpdated arrived before tree was built (count:" << vmNodes.size()
                            << "); fired onContactDirectoryReady instead of delta");
        fireNotification(&IContactListViewModelCallback::onContactDirectoryReady);
        return;
    }
    {
        std::scoped_lock lk(mTreeMutex);
        if (mTree)
        {
            mTree->updateNodes(vmNodes);
        }
    }
    fireNotification(&IContactListViewModelCallback::onGroupContactsUpdated, vmNodes);
}

void ContactListViewModel::onGroupContactsRemoved(const std::vector<std::string>& contactIds)
{
    CONTACT_LIST_VIEW_MODEL_LOG_DEBUG("onGroupContactsRemoved slice:" << static_cast<int>(mInterestedRelationType)
                         << ", count:" << contactIds.size());
    if (ensureTreeBuilt())
    {
        CONTACT_LIST_VIEW_MODEL_LOG_WARN("onGroupContactsRemoved arrived before tree was built (count:" << contactIds.size()
                            << "); fired onContactDirectoryReady instead of delta");
        fireNotification(&IContactListViewModelCallback::onContactDirectoryReady);
        return;
    }
    {
        std::scoped_lock lk(mTreeMutex);
        if (mTree)
        {
            mTree->removeNodes(contactIds);
        }
    }
    fireNotification(&IContactListViewModelCallback::onGroupContactsRemoved, contactIds);
}

void ContactListViewModel::onContactRelationsAdded(const ucf::service::model::ContactRelationArray& relations)
{
    auto filtered = filterRelationsForSlice(relations);
    CONTACT_LIST_VIEW_MODEL_LOG_DEBUG("onContactRelationsAdded slice:" << static_cast<int>(mInterestedRelationType)
                         << ", raw:" << relations.size() << ", kept:" << filtered.size());
    if (filtered.empty())
    {
        return;
    }

    auto vmRelations = utils::toVMRelations(filtered);
    if (ensureTreeBuilt())
    {
        CONTACT_LIST_VIEW_MODEL_LOG_WARN("onContactRelationsAdded arrived before tree was built (count:" << vmRelations.size()
                            << "); fired onContactDirectoryReady instead of delta");
        fireNotification(&IContactListViewModelCallback::onContactDirectoryReady);
        return;
    }
    {
        std::scoped_lock lk(mTreeMutex);
        if (mTree)
        {
            mTree->setRelations(vmRelations);
        }
    }
    for (const auto& r : vmRelations)
    {
        CONTACT_LIST_VIEW_MODEL_LOG_DEBUG("  relation+ id:" << r.id << ", parent:" << r.parentId << ", child:" << r.childId);
    }
    fireNotification(&IContactListViewModelCallback::onContactRelationsAdded, vmRelations);
}

void ContactListViewModel::onContactRelationsUpdated(const ucf::service::model::ContactRelationArray& relations)
{
    auto filtered = filterRelationsForSlice(relations);
    CONTACT_LIST_VIEW_MODEL_LOG_DEBUG("onContactRelationsUpdated slice:" << static_cast<int>(mInterestedRelationType)
                         << ", raw:" << relations.size() << ", kept:" << filtered.size());
    if (filtered.empty())
    {
        return;
    }

    auto vmRelations = utils::toVMRelations(filtered);
    if (ensureTreeBuilt())
    {
        CONTACT_LIST_VIEW_MODEL_LOG_WARN("onContactRelationsUpdated arrived before tree was built (count:" << vmRelations.size()
                            << "); fired onContactDirectoryReady instead of delta");
        fireNotification(&IContactListViewModelCallback::onContactDirectoryReady);
        return;
    }
    {
        std::scoped_lock lk(mTreeMutex);
        if (mTree)
        {
            mTree->setRelations(vmRelations);
        }
    }
    for (const auto& r : vmRelations)
    {
        CONTACT_LIST_VIEW_MODEL_LOG_DEBUG("  relation~ id:" << r.id << ", parent:" << r.parentId << ", child:" << r.childId);
    }
    fireNotification(&IContactListViewModelCallback::onContactRelationsUpdated, vmRelations);
}

void ContactListViewModel::onContactRelationsRemoved(const std::vector<std::string>& relationIds)
{
    CONTACT_LIST_VIEW_MODEL_LOG_DEBUG("onContactRelationsRemoved slice:" << static_cast<int>(mInterestedRelationType)
                         << ", incoming relationIds count:" << relationIds.size());
    if (ensureTreeBuilt())
    {
        CONTACT_LIST_VIEW_MODEL_LOG_WARN("onContactRelationsRemoved arrived before tree was built (count:" << relationIds.size()
                            << "); fired onContactDirectoryReady instead of delta");
        fireNotification(&IContactListViewModelCallback::onContactDirectoryReady);
        return;
    }

    std::vector<model::RemovedRelationInfo> removed;
    {
        std::scoped_lock lk(mTreeMutex);
        if (mTree)
        {
            removed = mTree->removeRelationsByIds(relationIds);
        }
    }
    CONTACT_LIST_VIEW_MODEL_LOG_DEBUG("onContactRelationsRemoved matched in this slice:" << removed.size()
                         << " of " << relationIds.size());
    if (removed.empty())
    {
        return;
    }

    std::vector<model::ContactRelationData> payload;
    payload.reserve(removed.size());
    for (auto& r : removed)
    {
        CONTACT_LIST_VIEW_MODEL_LOG_DEBUG("  relation- id:" << r.relationId << ", oldParent:" << r.oldParentId
                             << ", child:" << r.childId);
        payload.push_back({std::move(r.relationId),
                           std::move(r.oldParentId),
                           std::move(r.childId),
                           mInterestedRelationType});
    }
    fireNotification(&IContactListViewModelCallback::onContactRelationsRemoved, payload);
}

} // namespace commonHead::viewModels
