#include "AccountManager.h"

#include <algorithm>
#include <utility>

#include <ucf/services/DataWarehouseSchema/DataWarehouseSchemas.h>
#include <ucf/services/DataWarehouseService/DatabaseConfig.h>
#include <ucf/utilities/FilePathUtils/FilePathUtils.h>
#include <ucf/utilities/UUIDUtils/UUIDUtils.h>

namespace ucf::service {
namespace {

std::optional<std::string> userDatabaseId(const std::string& userId)
{
    // Keep one lowercase ID per directory, including on case-insensitive filesystems.
    // UUID text is ASCII, so reject other bytes before passing it to UUIDUtils.
    const bool hasNonCanonicalCharacters = std::ranges::any_of(userId, [](unsigned char c) {
        return c >= 0x80 || (c >= 'A' && c <= 'F');
    });
    if (hasNonCanonicalCharacters || !utilities::UUIDUtils::isValidUUID(userId))
    {
        return std::nullopt;
    }
    return "user:" + userId;
}

} // namespace

AccountManager::AccountManager(IDataWarehouseService& warehouse, std::filesystem::path appDataRoot)
    : mWarehouse(warehouse)
    , mAppDataRoot(std::move(appDataRoot))
{
}

std::optional<std::string> AccountManager::openUserDatabase(const std::string& userId) const
{
    const auto dbId = userDatabaseId(userId);
    if (!dbId)
    {
        return std::nullopt;
    }

    const auto path = mAppDataRoot / "users" / userId / "user.db";
    const model::SqliteDBConfig config(*dbId, utilities::FilePathUtils::utf8FromPath(path));
    const auto result = mWarehouse.initializeDB(config, db::schema::userDatabaseTables());
    if (result == InitializeDBResult::Created || result == InitializeDBResult::AlreadyExists)
    {
        return dbId;
    }
    return std::nullopt;
}

DbCloseResult AccountManager::closeUserDatabase(const std::string& userId) const
{
    const auto dbId = userDatabaseId(userId);
    return dbId ? mWarehouse.closeDB(*dbId) : DbCloseResult::Failed;
}

} // namespace ucf::service
