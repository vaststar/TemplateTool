#pragma once

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <ucf/services/AccountService/AccountTypes.h>

namespace ucf::framework {
class ICoreFramework;
using ICoreFrameworkWPtr = std::weak_ptr<ICoreFramework>;
}

namespace ucf::service {

class IDataWarehouseService;

class AccountDBAccess
{
public:
    explicit AccountDBAccess(framework::ICoreFrameworkWPtr coreFramework);

    [[nodiscard]] std::optional<std::vector<model::Account>> list() const;
    [[nodiscard]] std::optional<bool> contains(const std::string& accountId) const;
    [[nodiscard]] bool insert(const model::Account& account) const;
    [[nodiscard]] bool rename(const std::string& accountId, const std::string& displayName) const;
    [[nodiscard]] std::filesystem::path profilesDirectory() const;
    [[nodiscard]] bool prepareUserDatabase(const std::string& accountId,
                                           const std::filesystem::path& filePath) const;

private:
    struct Registry
    {
        std::shared_ptr<IDataWarehouseService> warehouse;
        std::string dbId;
    };

    [[nodiscard]] std::optional<Registry> registry() const;

    const framework::ICoreFrameworkWPtr mCoreFramework;
};

} // namespace ucf::service
