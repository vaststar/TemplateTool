#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <ucf/services/ContactService/IContactServiceCallback.h>

#include "ContactEntities.h"

namespace ucf::framework {
    class ICoreFramework;
    using ICoreFrameworkWPtr = std::weak_ptr<ICoreFramework>;
}

namespace ucf::service {

// Database I/O only: marshals in-memory objects to/from DB rows. Holds no cache.
class ContactDBAccess
{
public:
    using LoadPersonsCallback   = std::function<void(const model::PersonContactArray&)>;
    using LoadGroupsCallback    = std::function<void(const model::GroupContactArray&)>;
    using LoadRelationsCallback = std::function<void(const model::ContactRelationArray&)>;

    explicit ContactDBAccess(ucf::framework::ICoreFrameworkWPtr coreFramework);
    ~ContactDBAccess() = default;
    ContactDBAccess(const ContactDBAccess&) = delete;
    ContactDBAccess(ContactDBAccess&&) = delete;
    ContactDBAccess& operator=(const ContactDBAccess&) = delete;
    ContactDBAccess& operator=(ContactDBAccess&&) = delete;

public:
    // ===== Load (async) =====
    void loadPersonContacts(const std::string& dbId, LoadPersonsCallback callback) const;
    void loadGroupContacts(const std::string& dbId, LoadGroupsCallback callback) const;
    void loadContactRelations(const std::string& dbId, LoadRelationsCallback callback) const;

    // ===== Persist (sync) =====
    ContactWriteError insertPersonContacts(const std::string& dbId, const model::PersonContactArray& persons) const;
    ContactWriteError updatePersonContact(const std::string& dbId, const model::IPersonContactPtr& person) const;
    ContactWriteError deletePersonContact(const std::string& dbId, const std::string& contactId) const;

    ContactWriteError insertGroupContacts(const std::string& dbId, const model::GroupContactArray& groups) const;
    ContactWriteError updateGroupContact(const std::string& dbId, const model::IGroupContactPtr& group) const;
    ContactWriteError deleteGroupContact(const std::string& dbId, const std::string& contactId) const;

    ContactWriteError insertContactRelations(const std::string& dbId, const model::ContactRelationArray& relations) const;
    ContactWriteError updateContactRelation(const std::string& dbId, const model::IContactRelationPtr& relation) const;
    ContactWriteError deleteContactRelation(const std::string& dbId, const std::string& relationId) const;

private:
    const ucf::framework::ICoreFrameworkWPtr mCoreFrameworkWPtr;
};

} // namespace ucf::service
