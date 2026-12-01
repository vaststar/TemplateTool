#pragma once

#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "AccountDBAccess.h"

namespace ucf::service {

class AccountManager
{
public:
    explicit AccountManager(framework::ICoreFrameworkWPtr coreFramework);

    [[nodiscard]] std::optional<std::vector<model::Account>> list() const;
    [[nodiscard]] std::optional<model::Account> create(std::string displayName);
    [[nodiscard]] bool rename(const std::string& accountId, std::string displayName);

private:
    const AccountDBAccess mDatabase;
    mutable std::mutex mMutex;
};

} // namespace ucf::service
