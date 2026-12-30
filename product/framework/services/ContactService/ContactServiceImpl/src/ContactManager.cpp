#include "ContactManager.h"

#include "Adapters/ContactAdapter.h"
#include "ContactModel.h"
#include "ContactServiceLogger.h"

namespace ucf::service {

ContactManager::ContactManager(ucf::framework::ICoreFrameworkWPtr coreFramework)
    : mCoreFrameworkWPtr(coreFramework)
    , mContactModel(std::make_unique<ContactModel>(mCoreFrameworkWPtr))
    , mContactAdapter(std::make_unique<ucf::adapter::ContactAdapter>(mCoreFrameworkWPtr))
{
    SERVICE_LOG_DEBUG("ContactManager constructed, address: " << this);
}

ContactManager::~ContactManager()
{
    SERVICE_LOG_DEBUG("ContactManager destroying, address: " << this);
}

// ===== Read =====

model::PersonContactArray ContactManager::getPersonContactList() const
{
    std::scoped_lock lock(mMutex);
    return mSession ? mContactModel->getPersonContacts(mSession->account.id) : model::PersonContactArray{};
}

model::GroupContactArray ContactManager::getGroupContactList(
    std::optional<model::IGroupContact::GroupType> groupType) const
{
    std::scoped_lock lock(mMutex);
    return mSession ? mContactModel->getGroupContacts(mSession->account.id, groupType) : model::GroupContactArray{};
}

model::ContactRelationArray ContactManager::getContactRelations(
    std::optional<model::IContactRelation::RelationType> relationType) const
{
    std::scoped_lock lock(mMutex);
    return mSession ? mContactModel->getContactRelations(mSession->account.id, relationType) : model::ContactRelationArray{};
}

model::IPersonContactPtr ContactManager::getPersonContact(const std::string& contactId) const
{
    std::scoped_lock lock(mMutex);
    return mSession ? mContactModel->getPersonContact(mSession->account.id, contactId) : model::IPersonContactPtr{};
}

model::IGroupContactPtr ContactManager::getGroupContact(const std::string& contactId) const
{
    std::scoped_lock lock(mMutex);
    return mSession ? mContactModel->getGroupContact(mSession->account.id, contactId) : model::IGroupContactPtr{};
}

template <typename Entries, typename Method, typename Event>
Entries ContactManager::writeContacts(const Entries& entries, Method method, Event event)
{
    AccountSession session;
    Entries accepted;
    std::vector<ContactWriteFailure> failures;
    {
        std::scoped_lock lock(mMutex);
        if (!mSession)
        {
            return {};
        }
        session = *mSession;
        accepted = (mContactModel.get()->*method)(session.account.id, session.dbId, entries, failures);
    }
    if (!accepted.empty() && isCurrentSession(session))
    {
        notifySink(event, accepted, ContactNotificationSource::Local);
    }
    for (const auto& failure : failures)
    {
        if (isCurrentSession(session))
        {
            notifySink(&IContactNotificationSink::onContactWriteFailed, failure);
        }
    }
    return accepted;
}

// ===== Person writes =====

model::PersonContactArray ContactManager::addPersonContacts(const model::PersonContactArray& persons)
{
    return writeContacts(persons, &ContactModel::addPersonContacts, &IContactNotificationSink::onPersonContactsAdded);
}

model::PersonContactArray ContactManager::updatePersonContacts(const model::PersonContactArray& persons)
{
    return writeContacts(persons, &ContactModel::updatePersonContacts, &IContactNotificationSink::onPersonContactsUpdated);
}

std::vector<std::string> ContactManager::removePersonContacts(const std::vector<std::string>& contactIds)
{
    return writeContacts(contactIds, &ContactModel::removePersonContacts, &IContactNotificationSink::onPersonContactsRemoved);
}

// ===== Group writes =====

model::GroupContactArray ContactManager::addGroupContacts(const model::GroupContactArray& groups)
{
    return writeContacts(groups, &ContactModel::addGroupContacts, &IContactNotificationSink::onGroupContactsAdded);
}

model::GroupContactArray ContactManager::updateGroupContacts(const model::GroupContactArray& groups)
{
    return writeContacts(groups, &ContactModel::updateGroupContacts, &IContactNotificationSink::onGroupContactsUpdated);
}

std::vector<std::string> ContactManager::removeGroupContacts(const std::vector<std::string>& contactIds)
{
    return writeContacts(contactIds, &ContactModel::removeGroupContacts, &IContactNotificationSink::onGroupContactsRemoved);
}

// ===== Relation writes =====

model::ContactRelationArray ContactManager::addContactRelations(const model::ContactRelationArray& relations)
{
    return writeContacts(relations, &ContactModel::addContactRelations, &IContactNotificationSink::onContactRelationsAdded);
}

model::ContactRelationArray ContactManager::updateContactRelations(const model::ContactRelationArray& relations)
{
    return writeContacts(relations, &ContactModel::updateContactRelations, &IContactNotificationSink::onContactRelationsUpdated);
}

std::vector<std::string> ContactManager::removeContactRelations(const std::vector<std::string>& relationIds)
{
    return writeContacts(relationIds, &ContactModel::removeContactRelations, &IContactNotificationSink::onContactRelationsRemoved);
}

// ===== Lifecycle =====

void ContactManager::clearSession()
{
    std::scoped_lock lock(mMutex);
    releaseSessionLocked();
}

bool ContactManager::startSession(const AccountSession& session)
{
    std::scoped_lock lock(mMutex);
    if (mSession)
    {
        return false;
    }
    mContactModel->prepareDirectory(session.account.id, session.dbId);
    mSession = session;
    return true;
}

bool ContactManager::endSession(const AccountSession& session)
{
    std::scoped_lock lock(mMutex);
    if (!matchesSessionLocked(session))
    {
        return false;
    }
    releaseSessionLocked();
    return true;
}

bool ContactManager::endPreviousSession(const AccountSession& nextSession)
{
    std::scoped_lock lock(mMutex);
    if (!mSession || matchesSessionLocked(nextSession))
    {
        return false;
    }
    releaseSessionLocked();
    return true;
}

void ContactManager::releaseSessionLocked()
{
    if (mSession)
    {
        mContactModel->releaseDirectory(mSession->account.id);
        mSession.reset();
    }
}

bool ContactManager::matchesSessionLocked(const AccountSession& session) const
{
    return mSession && mSession->id == session.id &&
           mSession->account.id == session.account.id && mSession->dbId == session.dbId;
}

bool ContactManager::isCurrentSession(const AccountSession& session) const
{
    std::scoped_lock lock(mMutex);
    return matchesSessionLocked(session);
}

void ContactManager::loadContactDirectory()
{
    AccountSession session;
    ContactModel::LoadAction action;
    {
        std::scoped_lock lock(mMutex);
        if (!mSession)
        {
            return;
        }
        session = *mSession;
        action = mContactModel->beginLoad(session.account.id);
    }
    if (action == ContactModel::LoadAction::Cached)
    {
        if (isCurrentSession(session))
        {
            notifySink(&IContactNotificationSink::onDirectoryLoaded);
        }
        return;
    }
    if (action == ContactModel::LoadAction::Read)
    {
        mContactModel->loadDirectoryRows(session.dbId,
            [weakSelf = weak_from_this(), session](ContactModel::DirectoryRows rows) {
                auto self = weakSelf.lock();
                if (!self)
                {
                    return;
                }
                {
                    std::scoped_lock lock(self->mMutex);
                    if (!self->matchesSessionLocked(session))
                    {
                        return;
                    }
                    self->mContactModel->applyDirectoryRows(session.account.id, rows);
                }
                if (self->isCurrentSession(session))
                {
                    self->notifySink(&IContactNotificationSink::onDirectoryLoaded);
                }
            });
    }
}

bool ContactManager::isContactDirectoryReady() const
{
    std::scoped_lock lock(mMutex);
    return mSession && mContactModel->isContactDirectoryReady(mSession->account.id);
}

} // namespace ucf::service
