#pragma once

#include <ucf/CoreFramework/ICoreFramework.h>
#include <ucf/services/AccountService/AccountTypes.h>
#include <ucf/services/DataWarehouseService/IDataWarehouseService.h>

namespace ucf::service {

struct StoredAccount
{
    Account account;
    std::optional<std::string> refreshToken;
};

class AccountDBAccess final
{
public:
    explicit AccountDBAccess(framework::ICoreFrameworkWPtr coreFramework);

    [[nodiscard]] AccountResult<std::optional<AccountId>> readLastAccountId() const;
    [[nodiscard]] bool saveLastAccountId(const std::optional<AccountId>& id) const;
    [[nodiscard]] AccountResult<std::optional<StoredAccount>> readAccount(const std::string& dbId) const;
    [[nodiscard]] bool saveAccount(const std::string& dbId, const StoredAccount& entry) const;

    [[nodiscard]] std::optional<std::string> openAccountDatabase(const AccountId& id, bool createIfMissing) const;
    [[nodiscard]] DbCloseResult closeAccountDatabase(const std::string& dbId) const;

private:
    [[nodiscard]] std::shared_ptr<IDataWarehouseService> warehouse() const;
    [[nodiscard]] std::shared_ptr<class IClientInfoService> clientInfo() const;

    const framework::ICoreFrameworkWPtr mCoreFramework;
};

} // namespace ucf::service
