#include "ContactService.h"

#include <mutex>
#include <utility>

#include <ucf/CoreFramework/ICoreFramework.h>
#include <ucf/services/AccountService/IAccountService.h>
#include <ucf/services/ContactService/ContactServiceCreator.h>
#include <ucf/services/DataWarehouseService/IDataWarehouseService.h>
#include <ucf/services/NetworkService/INetworkService.h>
#include <ucf/services/ClientInfoService/IClientInfoService.h>

#include "ContactManager.h"
#include "ContactServiceLogger.h"

namespace ucf::service {

/////////////////////////////////////////////////////////////////////////////////////
////////////////////Start DataPrivate Logic///////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////

class ContactService::DataPrivate {
public:
    explicit DataPrivate(ucf::framework::ICoreFrameworkWPtr coreFramework);
    ucf::framework::ICoreFrameworkWPtr getCoreFramework() const;
    ContactManager& getManager();
    const ContactManager& getManager() const;

    enum class Subscription { None, Account, Warehouse };

    std::mutex mSubscriptionMutex;
    Subscription mSubscription = Subscription::None;

private:
    ucf::framework::ICoreFrameworkWPtr mCoreFrameworkWPtr;
    std::shared_ptr<ContactManager> mManager;
};

ContactService::DataPrivate::DataPrivate(ucf::framework::ICoreFrameworkWPtr coreFramework)
    : mCoreFrameworkWPtr(coreFramework)
    , mManager(std::make_shared<ContactManager>(coreFramework))
{
}

ucf::framework::ICoreFrameworkWPtr ContactService::DataPrivate::getCoreFramework() const
{
    return mCoreFrameworkWPtr;
}

ContactManager& ContactService::DataPrivate::getManager()
{
    return *mManager;
}

const ContactManager& ContactService::DataPrivate::getManager() const
{
    return *mManager;
}

/////////////////////////////////////////////////////////////////////////////////////
////////////////////Finish DataPrivate Logic//////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////

/////////////////////////////////////////////////////////////////////////////////////
////////////////////Start ContactService Logic////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////

namespace impl {
std::shared_ptr<IContactService> createContactService(ucf::framework::ICoreFrameworkWPtr coreFramework)
{
    return std::make_shared<ContactService>(coreFramework);
}
} // namespace impl

ContactService::ContactService(ucf::framework::ICoreFrameworkWPtr coreFramework)
    : mDataPrivate(std::make_unique<DataPrivate>(coreFramework))
{
    SERVICE_LOG_DEBUG("ContactService constructed, address: " << this);
}

ContactService::~ContactService()
{
    SERVICE_LOG_DEBUG("ContactService destroying, address: " << this);
}

void ContactService::initService()
{
    // Inject sink before registering DB callback so no early events are lost.
    auto self = shared_from_this();
    mDataPrivate->getManager().setNotificationSink(
        std::static_pointer_cast<IContactNotificationSink>(self));

    if (auto coreFramework = mDataPrivate->getCoreFramework().lock())
    {
        coreFramework->registerCallback(self);
        if (auto accountService = coreFramework->getService<IAccountService>().lock())
        {
            {
                std::scoped_lock lock(mDataPrivate->mSubscriptionMutex);
                mDataPrivate->getManager().enableAccountSessions();
                mDataPrivate->mSubscription = DataPrivate::Subscription::Account;
            }
            accountService->registerCallback(self);
            if (auto session = accountService->currentSession())
            {
                onUserSessionReady(*session);
            }
        }
        else if (auto dataWarehouseService = coreFramework->getService<IDataWarehouseService>().lock())
        {
            {
                std::scoped_lock lock(mDataPrivate->mSubscriptionMutex);
                mDataPrivate->mSubscription = DataPrivate::Subscription::Warehouse;
            }
            dataWarehouseService->registerCallback(self);
            SERVICE_LOG_DEBUG("registered DataWarehouseService callback");
        }
        else
        {
            SERVICE_LOG_ERROR("initService: DataWarehouseService unavailable");
        }
    }
    else
    {
        SERVICE_LOG_ERROR("initService: CoreFramework unavailable");
    }
}

void ContactService::deinitService()
{
    DataPrivate::Subscription subscription;
    {
        std::scoped_lock lock(mDataPrivate->mSubscriptionMutex);
        subscription = std::exchange(mDataPrivate->mSubscription, DataPrivate::Subscription::None);
    }

    const auto self = shared_from_this();
    if (auto coreFramework = mDataPrivate->getCoreFramework().lock())
    {
        coreFramework->unRegisterCallback(self);
        if (subscription == DataPrivate::Subscription::Account)
        {
            if (auto accountService = coreFramework->getService<IAccountService>().lock())
            {
                accountService->unRegisterCallback(self);
            }
        }
        else if (subscription == DataPrivate::Subscription::Warehouse)
        {
            if (auto warehouse = coreFramework->getService<IDataWarehouseService>().lock())
            {
                warehouse->unRegisterCallback(self);
            }
        }
    }
}

std::string ContactService::getServiceName() const
{
    return "ContactService";
}

std::vector<ServiceDependency> ContactService::dependencies() const
{
    return {
        { std::type_index(typeid(INetworkService)), DependencyKind::Required },
        { std::type_index(typeid(IDataWarehouseService)), DependencyKind::Required },
        { std::type_index(typeid(IClientInfoService)), DependencyKind::Required },
        { std::type_index(typeid(IAccountService)), DependencyKind::Optional }
    };
}

void ContactService::onServiceInitialized()
{
    SERVICE_LOG_DEBUG("ContactService initialized");
}

void ContactService::onCoreFrameworkExit()
{
    SERVICE_LOG_DEBUG("CoreFramework exit notification received");
}

void ContactService::OnDatabaseInitialized(const std::string& dbId)
{
    {
        std::scoped_lock lock(mDataPrivate->mSubscriptionMutex);
        if (mDataPrivate->mSubscription != DataPrivate::Subscription::Warehouse)
        {
            return;
        }
    }
    mDataPrivate->getManager().bindLegacyDatabase(dbId);
}

void ContactService::onUserSessionReady(const UserSession& session)
{
    auto& manager = mDataPrivate->getManager();
    const auto isCurrent = [&] {
        if (mDataPrivate->mSubscription != DataPrivate::Subscription::Account)
        {
            return false;
        }
        const auto coreFramework = mDataPrivate->getCoreFramework().lock();
        const auto accountService = coreFramework ? coreFramework->getService<IAccountService>().lock() : nullptr;
        const auto current = accountService ? accountService->currentSession() : std::nullopt;
        return current && current->sessionId == session.sessionId &&
               current->userId == session.userId && current->dbId == session.dbId;
    };
    {
        std::unique_lock lock(mDataPrivate->mSubscriptionMutex);
        if (!isCurrent())
        {
            return;
        }
        if (manager.endPreviousSession(session))
        {
            lock.unlock();
            fireNotification(&IContactServiceCallback::onContactDirectoryInvalidated);
            lock.lock();
            if (!isCurrent())
            {
                return;
            }
        }
        if (!manager.startSession(session))
        {
            return;
        }
    }
    manager.loadContactDirectory();
}

void ContactService::onUserSessionEnded(const UserSession& session)
{
    {
        std::scoped_lock lock(mDataPrivate->mSubscriptionMutex);
        if (mDataPrivate->mSubscription != DataPrivate::Subscription::Account ||
            !mDataPrivate->getManager().endSession(session))
        {
            return;
        }
    }
    fireNotification(&IContactServiceCallback::onContactDirectoryInvalidated);
}

// ===== Read =====

model::PersonContactArray ContactService::getPersonContactList() const
{
    return mDataPrivate->getManager().getPersonContactList();
}

model::GroupContactArray ContactService::getGroupContactList(
    std::optional<model::IGroupContact::GroupType> groupType) const
{
    return mDataPrivate->getManager().getGroupContactList(groupType);
}

model::ContactRelationArray ContactService::getContactRelations(
    std::optional<model::IContactRelation::RelationType> relationType) const
{
    return mDataPrivate->getManager().getContactRelations(relationType);
}

model::IPersonContactPtr ContactService::getPersonContact(const std::string& contactId) const
{
    return mDataPrivate->getManager().getPersonContact(contactId);
}

model::IGroupContactPtr ContactService::getGroupContact(const std::string& contactId) const
{
    return mDataPrivate->getManager().getGroupContact(contactId);
}

// ===== Batch write =====
// Events fire via the sink after persistence; not here.

void ContactService::addPersonContacts(const model::PersonContactArray& persons)
{
    SERVICE_LOG_DEBUG("addPersonContacts, count:" << persons.size());
    mDataPrivate->getManager().addPersonContacts(persons);
}

void ContactService::updatePersonContacts(const model::PersonContactArray& persons)
{
    SERVICE_LOG_DEBUG("updatePersonContacts, count:" << persons.size());
    mDataPrivate->getManager().updatePersonContacts(persons);
}

void ContactService::removePersonContacts(const std::vector<std::string>& contactIds)
{
    SERVICE_LOG_DEBUG("removePersonContacts, count:" << contactIds.size());
    mDataPrivate->getManager().removePersonContacts(contactIds);
}

void ContactService::addGroupContacts(const model::GroupContactArray& groups)
{
    SERVICE_LOG_DEBUG("addGroupContacts, count:" << groups.size());
    mDataPrivate->getManager().addGroupContacts(groups);
}

void ContactService::updateGroupContacts(const model::GroupContactArray& groups)
{
    SERVICE_LOG_DEBUG("updateGroupContacts, count:" << groups.size());
    mDataPrivate->getManager().updateGroupContacts(groups);
}

void ContactService::removeGroupContacts(const std::vector<std::string>& contactIds)
{
    SERVICE_LOG_DEBUG("removeGroupContacts, count:" << contactIds.size());
    mDataPrivate->getManager().removeGroupContacts(contactIds);
}

void ContactService::addContactRelations(const model::ContactRelationArray& relations)
{
    SERVICE_LOG_DEBUG("addContactRelations, count:" << relations.size());
    mDataPrivate->getManager().addContactRelations(relations);
}

void ContactService::updateContactRelations(const model::ContactRelationArray& relations)
{
    SERVICE_LOG_DEBUG("updateContactRelations, count:" << relations.size());
    mDataPrivate->getManager().updateContactRelations(relations);
}

void ContactService::removeContactRelations(const std::vector<std::string>& relationIds)
{
    SERVICE_LOG_DEBUG("removeContactRelations, count:" << relationIds.size());
    mDataPrivate->getManager().removeContactRelations(relationIds);
}

// ===== Lifecycle =====
void ContactService::loadContactDirectory()
{
    SERVICE_LOG_DEBUG("loadContactDirectory");
    mDataPrivate->getManager().loadContactDirectory();
}

bool ContactService::isContactDirectoryReady() const
{
    return mDataPrivate->getManager().isContactDirectoryReady();
}

// ===== IContactNotificationSink =====
void ContactService::onPersonContactsAdded(const model::PersonContactArray& persons, ContactNotificationSource /*src*/)
{
    SERVICE_LOG_DEBUG("fire onPersonContactsAdded, count:" << persons.size());
    fireNotification(&IContactServiceCallback::onPersonContactsAdded, persons);
}

void ContactService::onPersonContactsUpdated(const model::PersonContactArray& persons, ContactNotificationSource /*src*/)
{
    SERVICE_LOG_DEBUG("fire onPersonContactsUpdated, count:" << persons.size());
    fireNotification(&IContactServiceCallback::onPersonContactsUpdated, persons);
}

void ContactService::onPersonContactsRemoved(const std::vector<std::string>& contactIds, ContactNotificationSource /*src*/)
{
    SERVICE_LOG_DEBUG("fire onPersonContactsRemoved, count:" << contactIds.size());
    fireNotification(&IContactServiceCallback::onPersonContactsRemoved, contactIds);
}

void ContactService::onGroupContactsAdded(const model::GroupContactArray& groups, ContactNotificationSource /*src*/)
{
    SERVICE_LOG_DEBUG("fire onGroupContactsAdded, count:" << groups.size());
    fireNotification(&IContactServiceCallback::onGroupContactsAdded, groups);
}

void ContactService::onGroupContactsUpdated(const model::GroupContactArray& groups, ContactNotificationSource /*src*/)
{
    SERVICE_LOG_DEBUG("fire onGroupContactsUpdated, count:" << groups.size());
    fireNotification(&IContactServiceCallback::onGroupContactsUpdated, groups);
}

void ContactService::onGroupContactsRemoved(const std::vector<std::string>& contactIds, ContactNotificationSource /*src*/)
{
    SERVICE_LOG_DEBUG("fire onGroupContactsRemoved, count:" << contactIds.size());
    fireNotification(&IContactServiceCallback::onGroupContactsRemoved, contactIds);
}

void ContactService::onContactRelationsAdded(const model::ContactRelationArray& relations, ContactNotificationSource /*src*/)
{
    SERVICE_LOG_DEBUG("fire onContactRelationsAdded, count:" << relations.size());
    fireNotification(&IContactServiceCallback::onContactRelationsAdded, relations);
}

void ContactService::onContactRelationsUpdated(const model::ContactRelationArray& relations, ContactNotificationSource /*src*/)
{
    SERVICE_LOG_DEBUG("fire onContactRelationsUpdated, count:" << relations.size());
    fireNotification(&IContactServiceCallback::onContactRelationsUpdated, relations);
}

void ContactService::onContactRelationsRemoved(const std::vector<std::string>& relationIds, ContactNotificationSource /*src*/)
{
    SERVICE_LOG_DEBUG("fire onContactRelationsRemoved, count:" << relationIds.size());
    fireNotification(&IContactServiceCallback::onContactRelationsRemoved, relationIds);
}

void ContactService::onContactWriteFailed(const ContactWriteFailure& failure)
{
    SERVICE_LOG_ERROR("fire onContactWriteFailed, target:" << static_cast<int>(failure.target)
                      << ", action:" << static_cast<int>(failure.action)
                      << ", count:" << failure.targetIds.size()
                      << ", error:" << static_cast<int>(failure.error));
    fireNotification(&IContactServiceCallback::onContactWriteFailed, failure);
}

void ContactService::onDirectoryLoaded()
{
    SERVICE_LOG_DEBUG("fire onContactDirectoryReady");
    fireNotification(&IContactServiceCallback::onContactDirectoryReady);
}

void ContactService::onDirectoryLoadFailed(ContactDirectoryLoadError error)
{
    SERVICE_LOG_ERROR("fire onContactDirectoryLoadFailed, error:" << static_cast<int>(error));
    fireNotification(&IContactServiceCallback::onContactDirectoryLoadFailed, error);
}

/////////////////////////////////////////////////////////////////////////////////////
////////////////////Finish ContactService Logic///////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////

} // namespace ucf::service
