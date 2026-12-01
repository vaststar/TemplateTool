#pragma once

#include <optional>
#include <string>
#include <vector>

#include <ucf/services/AccountService/AccountTypes.h>
#include <ucf/services/ServiceDeclaration/IService.h>

namespace ucf::service {

class IAccountService : public IService
{
public:
    // An empty vector is a valid catalog. std::nullopt indicates a read failure.
    [[nodiscard]] virtual std::optional<std::vector<model::Account>> listAccounts() const = 0;

    // The service generates a UUID for accountId when creating the account.
    [[nodiscard]] virtual std::optional<model::Account> createAccount(std::string displayName) = 0;
    [[nodiscard]] virtual bool renameAccount(const std::string& accountId, std::string displayName) = 0;
};

} // namespace ucf::service
