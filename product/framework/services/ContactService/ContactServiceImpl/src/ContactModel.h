#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include <ucf/services/ContactService/IContactServiceCallback.h>

#include "ContactEntities.h"

namespace ucf::framework {
    class ICoreFramework;
    using ICoreFrameworkWPtr = std::weak_ptr<ICoreFramework>;
}

namespace ucf::service {

class ContactDBAccess;

// The Manager serializes access to the keyed directory data.
class ContactModel
{
public:
    explicit ContactModel(ucf::framework::ICoreFrameworkWPtr coreFramework);
    ~ContactModel();
    ContactModel(const ContactModel&) = delete;
    ContactModel(ContactModel&&) = delete;
    ContactModel& operator=(const ContactModel&) = delete;
    ContactModel& operator=(ContactModel&&) = delete;

public:
    // ===== Read =====
    // Group / relation reads accept an optional filter; std::nullopt means "all".
    model::PersonContactArray   getPersonContacts(const std::string& userId) const;
    model::GroupContactArray    getGroupContacts(
        const std::string& userId,
        std::optional<model::IGroupContact::GroupType> groupType = std::nullopt) const;
    model::ContactRelationArray getContactRelations(
        const std::string& userId,
        std::optional<model::IContactRelation::RelationType> relationType = std::nullopt) const;
    model::IPersonContactPtr    getPersonContact(const std::string& userId, const std::string& contactId) const;
    model::IGroupContactPtr     getGroupContact(const std::string& userId, const std::string& contactId) const;

    // ===== Batch write: memory first then DB; returns items that actually took effect =====
    model::PersonContactArray addPersonContacts(const std::string& userId, const std::string& dbId,
        const model::PersonContactArray& persons, std::vector<ContactWriteFailure>& failures);
    model::PersonContactArray updatePersonContacts(const std::string& userId, const std::string& dbId,
        const model::PersonContactArray& persons, std::vector<ContactWriteFailure>& failures);
    std::vector<std::string>  removePersonContacts(const std::string& userId, const std::string& dbId,
        const std::vector<std::string>& contactIds, std::vector<ContactWriteFailure>& failures);

    model::GroupContactArray addGroupContacts(const std::string& userId, const std::string& dbId,
        const model::GroupContactArray& groups, std::vector<ContactWriteFailure>& failures);
    model::GroupContactArray updateGroupContacts(const std::string& userId, const std::string& dbId,
        const model::GroupContactArray& groups, std::vector<ContactWriteFailure>& failures);
    std::vector<std::string> removeGroupContacts(const std::string& userId, const std::string& dbId,
        const std::vector<std::string>& contactIds, std::vector<ContactWriteFailure>& failures);

    // Relations are identified by a surrogate id (getRelationId). For add() the caller
    // may leave the id empty and the model assigns a UUID before persisting; update()
    // looks up the row by id and may change parentId / relationType in place.
    model::ContactRelationArray addContactRelations(const std::string& userId, const std::string& dbId,
        const model::ContactRelationArray& relations, std::vector<ContactWriteFailure>& failures);
    model::ContactRelationArray updateContactRelations(const std::string& userId, const std::string& dbId,
        const model::ContactRelationArray& relations, std::vector<ContactWriteFailure>& failures);
    std::vector<std::string>    removeContactRelations(const std::string& userId, const std::string& dbId,
        const std::vector<std::string>& relationIds, std::vector<ContactWriteFailure>& failures);

    enum class LoadAction { None, Cached, Read };

    struct DirectoryRows
    {
        model::PersonContactArray persons;
        model::GroupContactArray groups;
        model::ContactRelationArray relations;
    };

    void prepareDirectory(const std::string& userId, const std::string& dbId);
    void releaseDirectory(const std::string& userId);
    LoadAction beginLoad(const std::string& userId);
    void loadDirectoryRows(const std::string& dbId, std::function<void(DirectoryRows)> completed) const;
    void applyDirectoryRows(const std::string& userId, const DirectoryRows& rows);
    bool isContactDirectoryReady(const std::string& userId) const;

private:
    enum class LoadStage { DbBound, Loading, Cached, Ready };

    struct DirectoryState
    {
        std::string dbId;
        std::unordered_map<std::string, std::shared_ptr<model::PersonContact>> personContacts;
        std::unordered_map<std::string, std::shared_ptr<model::GroupContact>> groupContacts;
        // Use the surrogate relation ID so moving a relation preserves its identity.
        std::unordered_map<std::string, std::shared_ptr<model::ContactRelation>> contactRelations;
        LoadStage loadStage = LoadStage::DbBound;
        bool persistenceFailed = false;
    };

    // Memory-only primitives (do not touch the DB).
    static model::PersonContactArray addPersonContactsInMemory(DirectoryState& directory, const model::PersonContactArray& persons);
    static model::PersonContactArray updatePersonContactsInMemory(DirectoryState& directory, const model::PersonContactArray& persons);
    static std::vector<std::string> removePersonContactsInMemory(DirectoryState& directory, const std::vector<std::string>& contactIds);
    static model::GroupContactArray addGroupContactsInMemory(DirectoryState& directory, const model::GroupContactArray& groups);
    static model::GroupContactArray updateGroupContactsInMemory(DirectoryState& directory, const model::GroupContactArray& groups);
    static std::vector<std::string> removeGroupContactsInMemory(DirectoryState& directory, const std::vector<std::string>& contactIds);
    static model::ContactRelationArray addContactRelationsInMemory(DirectoryState& directory, const model::ContactRelationArray& relations);
    static model::ContactRelationArray updateContactRelationsInMemory(DirectoryState& directory, const model::ContactRelationArray& relations);
    static std::vector<std::string> removeContactRelationsInMemory(DirectoryState& directory, const std::vector<std::string>& relationIds);

    const DirectoryState* findDirectory(const std::string& userId) const;

    std::unordered_map<std::string, DirectoryState> mUserDirectories;
    const std::unique_ptr<ContactDBAccess> mContactDBAccess;
};

} // namespace ucf::service
