#pragma once

#include <memory>
#include <variant>

#include <ucf/CoreFramework/ICoreFramework.h>
#include <ucf/services/AccountService/AccountTypes.h>

#include "AccountStartup.h"

namespace ucf::service {

class AccountDBAccess;
enum class DbCloseResult;

class AccountModel final
{
public:
    explicit AccountModel(framework::ICoreFrameworkWPtr coreFramework);
    ~AccountModel();

    using OpenResult = std::variant<UserSession, UserDataOpenResult>;

    [[nodiscard]] std::variant<RestoreTarget, UserDataOpenResult> lastSession() const;
    [[nodiscard]] OpenResult openSavedSession(const RestoreTarget& target) const;
    [[nodiscard]] OpenResult enterGuest() const;
    [[nodiscard]] OpenResult prepareRemoteUserData(const RemoteAccountIdentity& identity) const;
    [[nodiscard]] bool saveLastSession(const LastSessionRecord& record) const;
    [[nodiscard]] std::optional<LastSessionRecord> clearLastSession() const;
    [[nodiscard]] DbCloseResult closeUserSession(const UserSession& session) const;

private:
    [[nodiscard]] OpenResult openUserData(const UserDataId& dataId, bool createIfMissing) const;

    const std::unique_ptr<AccountDBAccess> mAccountDBAccess;
};

} // namespace ucf::service
