#include "ContactManager.h"

#include <utility>

#include <ucf/CoreFramework/ICoreFramework.h>
#include <ucf/services/ClientInfoService/IClientInfoService.h>
#include <ucf/services/DataWarehouseService/DatabaseConfig.h>

#include "Adapters/ContactAdapter.h"
#include "ContactModel.h"
#include "ContactServiceLogger.h"

namespace ucf::service {

ContactManager::ContactManager(ucf::framework::ICoreFrameworkWPtr coreFramework)
    : mCoreFrameworkWPtr(coreFramework)
    , mContactModel(std::make_unique<ContactModel>(coreFramework))
    , mContactAdapter(std::make_unique<ucf::adapter::ContactAdapter>(coreFramework))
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
    return mSession ? mContactModel->getPersonContacts(mSession->userId) : model::PersonContactArray{};
}

model::GroupContactArray ContactManager::getGroupContactList(
    std::optional<model::IGroupContact::GroupType> groupType) const
{
    std::scoped_lock lock(mMutex);
    return mSession ? mContactModel->getGroupContacts(mSession->userId, groupType) : model::GroupContactArray{};
}

model::ContactRelationArray ContactManager::getContactRelations(
    std::optional<model::IContactRelation::RelationType> relationType) const
{
    std::scoped_lock lock(mMutex);
    return mSession ? mContactModel->getContactRelations(mSession->userId, relationType) : model::ContactRelationArray{};
}

model::IPersonContactPtr ContactManager::getPersonContact(const std::string& contactId) const
{
    std::scoped_lock lock(mMutex);
    return mSession ? mContactModel->getPersonContact(mSession->userId, contactId) : model::IPersonContactPtr{};
}

model::IGroupContactPtr ContactManager::getGroupContact(const std::string& contactId) const
{
    std::scoped_lock lock(mMutex);
    return mSession ? mContactModel->getGroupContact(mSession->userId, contactId) : model::IGroupContactPtr{};
}

template <typename Entries, typename Method, typename Event>
Entries ContactManager::writeContacts(const Entries& entries, Method method, Event event)
{
    UserSession session;
    Entries accepted;
    std::vector<ContactWriteFailure> failures;
    {
        std::scoped_lock lock(mMutex);
        if (!mSession)
        {
            return {};
        }
        session = *mSession;
        const auto dbId = session.dbId.empty() ? legacyDatabaseId() : session.dbId;
        accepted = (mContactModel.get()->*method)(session.userId, dbId, entries, failures);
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

std::string ContactManager::legacyDatabaseId() const
{
    const auto coreFramework = mCoreFrameworkWPtr.lock();
    const auto clientInfo = coreFramework ? coreFramework->getService<IClientInfoService>().lock() : nullptr;
    return clientInfo ? clientInfo->getSharedDBConfig().getDBId() : std::string{};
}

void ContactManager::bindLegacyDatabase(const std::string& dbId)
{
    if (dbId.empty() || legacyDatabaseId() != dbId)
    {
        return;
    }
    {
        std::scoped_lock lock(mMutex);
        if (mUsesAccountSessions || !mSession || (!mSession->dbId.empty() && mSession->dbId != dbId))
        {
            return;
        }
        if (mSession->dbId.empty())
        {
            mContactModel->prepareDirectory(mSession->userId, dbId);
            mSession->dbId = dbId;
        }
    }
    loadContactDirectory();
}

void ContactManager::enableAccountSessions()
{
    std::scoped_lock lock(mMutex);
    releaseSessionLocked();
    mUsesAccountSessions = true;
}

bool ContactManager::startSession(const UserSession& session)
{
    if (session.userId.empty() || session.sessionId.empty() || session.dbId.empty())
    {
        return false;
    }
    std::scoped_lock lock(mMutex);
    if (!mUsesAccountSessions || mSession)
    {
        return false;
    }
    mContactModel->prepareDirectory(session.userId, session.dbId);
    mSession = session;
    return true;
}

bool ContactManager::endSession(const UserSession& session)
{
    std::scoped_lock lock(mMutex);
    if (!mUsesAccountSessions || !matchesSessionLocked(session))
    {
        return false;
    }
    releaseSessionLocked();
    return true;
}

bool ContactManager::endPreviousSession(const UserSession& nextSession)
{
    std::scoped_lock lock(mMutex);
    if (!mUsesAccountSessions || !mSession || matchesSessionLocked(nextSession))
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
        mContactModel->releaseDirectory(mSession->userId);
        mSession.reset();
    }
}

bool ContactManager::matchesSessionLocked(const UserSession& session) const
{
    return mSession && mSession->sessionId == session.sessionId &&
           mSession->userId == session.userId && mSession->dbId == session.dbId;
}

bool ContactManager::isCurrentSession(const UserSession& session) const
{
    std::scoped_lock lock(mMutex);
    return matchesSessionLocked(session);
}

void ContactManager::loadContactDirectory()
{
    UserSession session;
    ContactModel::LoadAction action;
    {
        std::scoped_lock lock(mMutex);
        if (!mSession || mSession->dbId.empty())
        {
            return;
        }
        session = *mSession;
        action = mContactModel->beginLoad(session.userId);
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
                    self->mContactModel->applyDirectoryRows(session.userId, rows);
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
    return mSession && mContactModel->isContactDirectoryReady(mSession->userId);
}

} // namespace ucf::service
