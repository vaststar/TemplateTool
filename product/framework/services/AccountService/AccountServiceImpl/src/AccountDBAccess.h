#pragma once

#include <optional>

#include <ucf/CoreFramework/ICoreFramework.h>
#include <ucf/services/AccountService/AccountTypes.h>
#include <ucf/services/DataWarehouseService/IDataWarehouseService.h>

#include "AccountStartup.h"

namespace ucf::service {

class AccountDBAccess final
{
public:
    explicit AccountDBAccess(framework::ICoreFrameworkWPtr coreFramework);

    [[nodiscard]] std::optional<AccountStartup> loadStartup() const;
    [[nodiscard]] std::optional<UserDataId> findOrCreateRemoteDataId(const RemoteAccountIdentity& identity) const;
    [[nodiscard]] std::optional<RemoteAccountIdentity> findRemoteAccount(const UserDataId& dataId) const;
    [[nodiscard]] bool saveGuestDataId(const UserDataId& dataId) const;
    [[nodiscard]] bool saveLastSession(const LastSessionRecord& record) const;
    [[nodiscard]] std::optional<std::string> openUserDataDatabase(const UserDataId& dataId,
                                                                 bool createIfMissing) const;
    [[nodiscard]] DbCloseResult closeUserDataDatabase(const std::string& dbId) const;

private:
    [[nodiscard]] std::shared_ptr<IDataWarehouseService> warehouse() const;
    [[nodiscard]] std::optional<std::string> sharedDatabaseId() const;
    [[nodiscard]] std::string appDataRoot() const;

    const framework::ICoreFrameworkWPtr mCoreFramework;
};

} // namespace ucf::service
