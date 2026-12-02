#pragma once

#include <string>
#include <vector>

#include <ucf/services/ContactService/IContactEntities.h>

namespace ucf::service {

// Reason for a directory load failure; loadContactDirectory() can be retried after a failure.
enum class ContactDirectoryLoadError
{
    Unknown,
    DatabaseNotBound,
    DatabaseReadFailed,
};

enum class ContactWriteTarget
{
    Person,
    Group,
    Relation,
};

enum class ContactWriteAction
{
    Add,
    Update,
    Remove,
};

enum class ContactWriteError
{
    None,
    StorageUnavailable,
    DatabaseNotReady,
    DatabaseWriteFailed,
};

struct ContactWriteFailure
{
    ContactWriteTarget target{ContactWriteTarget::Person};
    ContactWriteAction action{ContactWriteAction::Update};
    std::vector<std::string> targetIds;
    ContactWriteError error{ContactWriteError::None};
};

class IContactServiceCallback
{
public:
    IContactServiceCallback() = default;
    IContactServiceCallback(const IContactServiceCallback&) = delete;
    IContactServiceCallback(IContactServiceCallback&&) = delete;
    IContactServiceCallback& operator=(const IContactServiceCallback&) = delete;
    IContactServiceCallback& operator=(IContactServiceCallback&&) = delete;
    virtual ~IContactServiceCallback() = default;

public:
    // The previous directory is no longer current. Discard its displayed data.
    virtual void onContactDirectoryInvalidated() {}

    // The current directory is ready to read.
    virtual void onContactDirectoryReady() {}

    // Directory load failed; retry via loadContactDirectory().
    virtual void onContactDirectoryLoadFailed(ContactDirectoryLoadError /*error*/) {}

    // Memory was updated, but the corresponding database write failed.
    virtual void onContactWriteFailed(const ContactWriteFailure& /*failure*/) {}

    // ===== Person contacts =====
    virtual void onPersonContactsAdded(const model::PersonContactArray& /*persons*/) {}
    virtual void onPersonContactsUpdated(const model::PersonContactArray& /*persons*/) {}
    virtual void onPersonContactsRemoved(const std::vector<std::string>& /*contactIds*/) {}

    // ===== Group contacts =====
    virtual void onGroupContactsAdded(const model::GroupContactArray& /*groups*/) {}
    virtual void onGroupContactsUpdated(const model::GroupContactArray& /*groups*/) {}
    virtual void onGroupContactsRemoved(const std::vector<std::string>& /*contactIds*/) {}

    // ===== Relations =====
    virtual void onContactRelationsAdded(const model::ContactRelationArray& /*relations*/) {}
    virtual void onContactRelationsUpdated(const model::ContactRelationArray& /*relations*/) {}
    virtual void onContactRelationsRemoved(const std::vector<std::string>& /*relationIds*/) {}
};

} // namespace ucf::service

