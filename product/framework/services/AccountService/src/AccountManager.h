#pragma once

#include <filesystem>
#include <optional>
#include <string>

#include <ucf/services/DataWarehouseService/IDataWarehouseService.h>

namespace ucf::service {

class AccountManager final
{
public:
    AccountManager(IDataWarehouseService& warehouse, std::filesystem::path appDataRoot);

    [[nodiscard]] std::optional<std::string> openUserDatabase(const std::string& userId) const;
    DbCloseResult closeUserDatabase(const std::string& userId) const;

private:
    IDataWarehouseService& mWarehouse;
    const std::filesystem::path mAppDataRoot;
};

} // namespace ucf::service
