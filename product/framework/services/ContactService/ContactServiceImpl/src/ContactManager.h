#pragma once

#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include <ucf/services/AccountService/AccountTypes.h>
#include <ucf/utilities/SinkNotifier/SinkNotifier.h>

#include "ContactEntities.h"
#include "ContactNotificationSink.h"

namespace ucf::framework {
    class ICoreFramework;
    using ICoreFrameworkWPtr = std::weak_ptr<ICoreFramework>;
}
namespace ucf::adapter {
    class ContactAdapter;
}

namespace ucf::service {

class ContactModel;

// Selects the directory used by the current service and delegates its data operations.
class ContactManager final
    : public ucf::utilities::SinkNotifier<IContactNotificationSink>
    , public std::enable_shared_from_this<ContactManager>
{
public:
    explicit ContactManager(ucf::framework::ICoreFrameworkWPtr coreFramework);
    ~ContactManager();
    ContactManager(const ContactManager&) = delete;
    ContactManager(ContactManager&&) = delete;
    ContactManager& operator=(const ContactManager&) = delete;
    ContactManager& operator=(ContactManager&&) = delete;

public:
    // ===== Read =====
    model::PersonContactArray   getPersonContactList() const;
    model::GroupContactArray    getGroupContactList(
        std::optional<model::IGroupContact::GroupType> groupType = std::nullopt) const;
    model::ContactRelationArray getContactRelations(
        std::optional<model::IContactRelation::RelationType> relationType = std::nullopt) const;
    model::IPersonContactPtr    getPersonContact(const std::string& contactId) const;
    model::IGroupContactPtr     getGroupContact(const std::string& contactId) const;

    // ===== Batch write =====
    model::PersonContactArray addPersonContacts(const model::PersonContactArray& persons);
    model::PersonContactArray updatePersonContacts(const model::PersonContactArray& persons);
    std::vector<std::string>  removePersonContacts(const std::vector<std::string>& contactIds);

    model::GroupContactArray addGroupContacts(const model::GroupContactArray& groups);
    model::GroupContactArray updateGroupContacts(const model::GroupContactArray& groups);
    std::vector<std::string> removeGroupContacts(const std::vector<std::string>& contactIds);

    model::ContactRelationArray   addContactRelations(const model::ContactRelationArray& relations);
    model::ContactRelationArray   updateContactRelations(const model::ContactRelationArray& relations);
    std::vector<std::string> removeContactRelations(const std::vector<std::string>& relationIds);

    // ===== Lifecycle =====
    void bindLegacyDatabase(const std::string& dbId);
    void enableAccountSessions();
    bool startSession(const UserSession& session);
    bool endSession(const UserSession& session);
    bool endPreviousSession(const UserSession& nextSession);
    void loadContactDirectory();
    bool isContactDirectoryReady() const;

private:
    std::string legacyDatabaseId() const;
    void releaseSessionLocked();
    bool matchesSessionLocked(const UserSession& session) const;
    bool isCurrentSession(const UserSession& session) const;

    template <typename Entries, typename Method, typename Event>
    Entries writeContacts(const Entries& entries, Method method, Event event);

    const ucf::framework::ICoreFrameworkWPtr mCoreFrameworkWPtr;
    const std::unique_ptr<ContactModel> mContactModel;
    const std::unique_ptr<ucf::adapter::ContactAdapter> mContactAdapter;

    // Keeps writes and session changes serialized, including the database call.
    mutable std::mutex mMutex;
    // An empty scope is the legacy directory before its database-ready event.
    std::optional<UserSession> mSession{std::in_place};
    bool mUsesAccountSessions = false;
};

} // namespace ucf::service
