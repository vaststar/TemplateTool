#pragma once

#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include <ucf/CoreFramework/ICoreFramework.h>
#include <ucf/services/AccountService/AccountServiceImplExport.h>
#include <ucf/services/AccountService/AccountTypes.h>

namespace ucf::service {

class IDataWarehouseService;
enum class DbCloseResult;

class AccountDBAccess final
{
public:
    ACCOUNT_SERVICE_IMPL_API explicit AccountDBAccess(framework::ICoreFrameworkWPtr coreFramework);

    [[nodiscard]] bool bindSharedDatabase(const std::string& dbId);
    [[nodiscard]] bool loadAutoLoginUserId(std::optional<std::string>& candidate) const;
    [[nodiscard]] std::vector<AccountInfo> listAccounts() const;
    [[nodiscard]] std::optional<AccountInfo> getAccount(const std::string& userId) const;
    [[nodiscard]] bool insertProfile(const std::string& userId, const std::optional<std::string>& displayName) const;
    [[nodiscard]] bool updateDisplayName(const std::string& userId,
                                         const std::optional<std::string>& displayName) const;
    [[nodiscard]] std::optional<bool> loadLocalProfileRestorePermission(const std::string& userId) const;
    [[nodiscard]] bool saveRememberedAccount(const std::string& userId, bool remember) const;

    [[nodiscard]] ACCOUNT_SERVICE_IMPL_API std::optional<std::string> openUserDatabase(const std::string& userId) const;
    ACCOUNT_SERVICE_IMPL_API DbCloseResult closeUserDatabase(const std::string& userId) const;

private:
    [[nodiscard]] std::vector<AccountInfo> readAccounts(const std::optional<std::string>& userId) const;
    [[nodiscard]] std::string sharedDatabaseId() const;
    [[nodiscard]] std::shared_ptr<IDataWarehouseService> getDataWarehouseService() const;

    const framework::ICoreFrameworkWPtr mCoreFrameworkWPtr;
    mutable std::mutex mSharedDatabaseMutex;
    std::string mSharedDatabaseId;
};

} // namespace ucf::service
