#include "AccountDBAccess.h"

#include <algorithm>
#include <utility>

#include <ucf/services/ClientInfoService/IClientInfoService.h>
#include <ucf/services/DataWarehouseSchema/DataWarehouseSchemas.h>
#include <ucf/services/DataWarehouseService/DatabaseConfig.h>
#include <ucf/services/DataWarehouseService/DatabaseDataRecord.h>
#include <ucf/services/DataWarehouseService/IDataWarehouseService.h>
#include <ucf/utilities/FilePathUtils/FilePathUtils.h>
#include <ucf/utilities/UUIDUtils/UUIDUtils.h>

namespace ucf::service {
namespace {

std::optional<std::string> readOptionalText(const model::DatabaseDataValue& value)
{
    if (value.isNull())
    {
        return std::nullopt;
    }
    return value.getStringValue();
}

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

AccountDBAccess::AccountDBAccess(framework::ICoreFrameworkWPtr coreFramework)
    : mCoreFrameworkWPtr(std::move(coreFramework))
{
}

bool AccountDBAccess::bindSharedDatabase(const std::string& dbId)
{
    if (dbId.empty())
    {
        return false;
    }

    std::scoped_lock lock(mSharedDatabaseMutex);
    if (mSharedDatabaseId.empty())
    {
        mSharedDatabaseId = dbId;
    }
    return mSharedDatabaseId == dbId;
}

bool AccountDBAccess::loadAutoLoginUserId(std::optional<std::string>& candidate) const
{
    candidate.reset();
    const auto sharedDbId = sharedDatabaseId();
    const auto warehouse = sharedDbId.empty() ? nullptr : getDataWarehouseService();
    if (!warehouse || !warehouse->isDatabaseReady(sharedDbId))
    {
        return false;
    }

    using Table = db::schema::RememberedAccountTable;

    // Warehouse invokes the query callback before returning.
    warehouse->fetchFromDatabase(sharedDbId, Table::TableName,
        {Table::UserIdField, Table::AutoLoginEnabledField},
        {{Table::SlotField, Table::LastUsedSlot, model::DBOperatorType::Equal}},
        [&candidate](const model::DatabaseDataRecords& rows) {
            if (rows.size() != 1 || rows.front().getColumnData(Table::AutoLoginEnabledField).getIntValue() != 1)
            {
                return;
            }

            auto userId = rows.front().getColumnData(Table::UserIdField).getStringValue();
            if (!userId.empty())
            {
                candidate = std::move(userId);
            }
        });
    return true;
}

std::vector<AccountInfo> AccountDBAccess::listAccounts() const
{
    auto accounts = readAccounts(std::nullopt);
    std::ranges::sort(accounts, {}, &AccountInfo::userId);
    return accounts;
}

std::optional<AccountInfo> AccountDBAccess::getAccount(const std::string& userId) const
{
    auto accounts = readAccounts(userId);
    if (accounts.empty())
    {
        return std::nullopt;
    }
    return std::move(accounts.front());
}

std::vector<AccountInfo> AccountDBAccess::readAccounts(const std::optional<std::string>& userId) const
{
    const auto sharedDbId = sharedDatabaseId();
    const auto warehouse = sharedDbId.empty() ? nullptr : getDataWarehouseService();
    if (!warehouse)
    {
        return {};
    }

    using Table = db::schema::LocalProfileTable;
    model::ListsOfWhereCondition conditions;
    if (userId)
    {
        conditions = {{Table::UserIdField, *userId, model::DBOperatorType::Equal}};
    }

    std::vector<AccountInfo> accounts;
    warehouse->fetchFromDatabase(sharedDbId, Table::TableName,
        {Table::UserIdField, Table::DisplayNameField, Table::UsernameField, Table::EmailField}, conditions,
        [&accounts](const model::DatabaseDataRecords& rows) {
            accounts.reserve(rows.size());
            for (const auto& row : rows)
            {
                accounts.push_back({
                    row.getColumnData(Table::UserIdField).getStringValue(),
                    readOptionalText(row.getColumnData(Table::DisplayNameField)),
                    readOptionalText(row.getColumnData(Table::UsernameField)),
                    readOptionalText(row.getColumnData(Table::EmailField))
                });
            }
        });
    return accounts;
}

bool AccountDBAccess::insertProfile(const std::string& userId, const std::optional<std::string>& displayName) const
{
    using Table = db::schema::LocalProfileTable;
    const auto sharedDbId = sharedDatabaseId();
    const auto warehouse = sharedDbId.empty() ? nullptr : getDataWarehouseService();
    const auto name = displayName ? model::DatabaseDataValue{*displayName} : model::DatabaseDataValue{};
    return warehouse && warehouse->insertIntoDatabase(sharedDbId, Table::TableName,
        {Table::UserIdField, Table::DisplayNameField}, {{userId, name}});
}

bool AccountDBAccess::updateDisplayName(
    const std::string& userId, const std::optional<std::string>& displayName) const
{
    using Table = db::schema::LocalProfileTable;
    const auto sharedDbId = sharedDatabaseId();
    const auto warehouse = sharedDbId.empty() ? nullptr : getDataWarehouseService();
    const auto name = displayName && !displayName->empty()
        ? model::DatabaseDataValue{*displayName} : model::DatabaseDataValue{};
    return warehouse && warehouse->updateInDatabase(sharedDbId, Table::TableName,
        {Table::DisplayNameField}, {name},
        {{Table::UserIdField, userId, model::DBOperatorType::Equal}}) == 1;
}

std::optional<bool> AccountDBAccess::loadLocalProfileRestorePermission(const std::string& userId) const
{
    const auto sharedDbId = sharedDatabaseId();
    const auto warehouse = sharedDbId.empty() ? nullptr : getDataWarehouseService();
    if (!warehouse)
    {
        return std::nullopt;
    }

    using Table = db::schema::LocalProfileTable;
    std::optional<bool> permission;
    warehouse->fetchFromDatabase(sharedDbId, Table::TableName, {Table::AutoLoginAllowedField},
        {{Table::UserIdField, userId, model::DBOperatorType::Equal}},
        [&permission](const model::DatabaseDataRecords& rows) {
            if (rows.size() == 1)
            {
                permission = rows.front().getColumnData(Table::AutoLoginAllowedField).getIntValue() == 1;
            }
        });
    return permission;
}

bool AccountDBAccess::saveRememberedAccount(const std::string& userId, bool remember) const
{
    const auto sharedDbId = sharedDatabaseId();
    const auto warehouse = sharedDbId.empty() ? nullptr : getDataWarehouseService();
    if (!warehouse)
    {
        return false;
    }

    using Profile = db::schema::LocalProfileTable;
    using Account = db::schema::RememberedAccountTable;
    using model::DBOperatorType;
    return warehouse->atomicWrite(sharedDbId, [&] {
        if (warehouse->updateInDatabase(sharedDbId, Profile::TableName, {Profile::AutoLoginAllowedField}, {0},
                {{Profile::AutoLoginAllowedField, 1, DBOperatorType::Equal}}) < 0 ||
            warehouse->deleteFromDatabase(sharedDbId, Account::TableName,
                {{Account::SlotField, Account::LastUsedSlot, DBOperatorType::Equal}}) < 0)
        {
            return false;
        }
        if (!remember)
        {
            return true;
        }

        return warehouse->updateInDatabase(sharedDbId, Profile::TableName, {Profile::AutoLoginAllowedField}, {1},
                   {{Profile::UserIdField, userId, DBOperatorType::Equal}}) == 1 &&
               warehouse->insertIntoDatabase(sharedDbId, Account::TableName,
                   {Account::SlotField, Account::UserIdField, Account::AutoLoginEnabledField},
                   {{Account::LastUsedSlot, userId, 1}});
    });
}

std::optional<std::string> AccountDBAccess::openUserDatabase(const std::string& userId) const
{
    const auto dbId = userDatabaseId(userId);
    const auto coreFramework = mCoreFrameworkWPtr.lock();
    if (!dbId || !coreFramework)
    {
        return std::nullopt;
    }

    const auto warehouse = coreFramework->getService<IDataWarehouseService>().lock();
    const auto clientInfo = coreFramework->getService<IClientInfoService>().lock();
    if (!warehouse || !clientInfo)
    {
        return std::nullopt;
    }

    const auto appDataRoot = utilities::FilePathUtils::pathFromUtf8(clientInfo->getAppDataStoragePath());
    if (appDataRoot.empty())
    {
        return std::nullopt;
    }

    const auto path = appDataRoot / "users" / userId / "user.db";
    const model::SqliteDBConfig config(*dbId, utilities::FilePathUtils::utf8FromPath(path));
    const auto result = warehouse->initializeDB(config, db::schema::userDatabaseTables());
    if (result == InitializeDBResult::Created || result == InitializeDBResult::AlreadyExists)
    {
        return dbId;
    }
    return std::nullopt;
}

DbCloseResult AccountDBAccess::closeUserDatabase(const std::string& userId) const
{
    const auto dbId = userDatabaseId(userId);
    const auto warehouse = getDataWarehouseService();
    return dbId && warehouse ? warehouse->closeDB(*dbId) : DbCloseResult::Failed;
}

std::string AccountDBAccess::sharedDatabaseId() const
{
    std::scoped_lock lock(mSharedDatabaseMutex);
    return mSharedDatabaseId;
}

std::shared_ptr<IDataWarehouseService> AccountDBAccess::getDataWarehouseService() const
{
    const auto coreFramework = mCoreFrameworkWPtr.lock();
    return coreFramework ? coreFramework->getService<IDataWarehouseService>().lock() : nullptr;
}

} // namespace ucf::service
