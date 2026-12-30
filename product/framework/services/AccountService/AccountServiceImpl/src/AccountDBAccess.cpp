#include "AccountDBAccess.h"

#include <filesystem>

#include <ucf/services/ClientInfoService/IClientInfoService.h>
#include <ucf/services/DataWarehouseSchema/DataWarehouseSchemas.h>
#include <ucf/services/DataWarehouseService/DatabaseConfig.h>
#include <ucf/services/DataWarehouseService/DatabaseDataRecord.h>
#include <ucf/utilities/FilePathUtils/FilePathUtils.h>

namespace ucf::service {
namespace {

using StartupTable = db::schema::AccountStartupTable;
using ProfileTable = db::schema::AccountTable;

model::ListsOfWhereCondition singleRow(const char* key)
{
    return {{key, 1, model::DBOperatorType::Equal}};
}

model::DatabaseDataValue nullableText(const std::optional<std::string>& value)
{
    return value ? model::DatabaseDataValue{*value} : model::DatabaseDataValue{};
}

} // namespace

AccountDBAccess::AccountDBAccess(framework::ICoreFrameworkWPtr coreFramework)
    : mCoreFramework(std::move(coreFramework))
{
}

AccountResult<std::optional<AccountId>> AccountDBAccess::readLastAccountId() const
{
    const auto warehouseService = warehouse();
    const auto client = clientInfo();
    const auto dbId = client ? client->getSharedDatabaseId() : std::nullopt;
    if (!warehouseService || !dbId)
    {
        return AccountError::LocalDataUnavailable;
    }

    const auto slot = singleRow(StartupTable::SlotField);
    AccountResult<std::optional<AccountId>> result = AccountError::LocalDataUnavailable;
    bool noRow = false;
    warehouseService->fetchFromDatabase(*dbId, StartupTable::TableName, {StartupTable::LastAccountIdField}, slot,
        [&](const model::DatabaseDataRecords& rows) {
            noRow = rows.empty();
            if (rows.size() == 1)
            {
                const auto value = rows.front().getColumnData(StartupTable::LastAccountIdField);
                if (value.isNull())
                {
                    result = std::optional<AccountId>{};
                }
                else if (auto id = value.getStringValue(); isAccountId(id))
                {
                    result = std::optional<AccountId>{std::move(id)};
                }
            }
        });
    if (noRow && warehouseService->count(*dbId, StartupTable::TableName, slot) == 0)
    {
        return std::optional<AccountId>{};
    }
    return result;
}

bool AccountDBAccess::saveLastAccountId(const std::optional<AccountId>& id) const
{
    const auto warehouseService = warehouse();
    const auto client = clientInfo();
    const auto dbId = client ? client->getSharedDatabaseId() : std::nullopt;
    if (!warehouseService || !dbId)
    {
        return false;
    }

    const auto slot = singleRow(StartupTable::SlotField);
    return warehouseService->atomicWrite(*dbId, [&] {
        if (warehouseService->exists(*dbId, StartupTable::TableName, slot))
        {
            return warehouseService->updateInDatabase(*dbId, StartupTable::TableName,
                {StartupTable::LastAccountIdField}, {nullableText(id)}, slot) == 1;
        }
        return warehouseService->insertIntoDatabase(*dbId, StartupTable::TableName,
            {StartupTable::SlotField, StartupTable::LastAccountIdField}, {{1, nullableText(id)}});
    });
}

AccountResult<std::optional<StoredAccount>> AccountDBAccess::readAccount(const std::string& dbId) const
{
    const auto warehouseService = warehouse();
    if (!warehouseService)
    {
        return AccountError::LocalDataUnavailable;
    }

    AccountResult<std::optional<StoredAccount>> result = AccountError::LocalDataUnavailable;
    bool noRow = false;
    warehouseService->fetchFromDatabase(dbId, ProfileTable::TableName,
        {ProfileTable::AccountIdField, ProfileTable::DisplayNameField, ProfileTable::RefreshTokenField}, {},
        [&](const model::DatabaseDataRecords& rows) {
            noRow = rows.empty();
            if (rows.size() != 1)
            {
                return;
            }
            const auto& row = rows.front();
            auto id = row.getColumnData(ProfileTable::AccountIdField).getStringValue();
            const auto name = row.getColumnData(ProfileTable::DisplayNameField);
            if (!isAccountId(id) || name.isNull())
            {
                return;
            }
            const auto kind = id == GuestAccountId ? AccountKind::Guest : AccountKind::Registered;
            auto token = row.getColumnData(ProfileTable::RefreshTokenField).getStringValue();
            result = std::optional{StoredAccount{
                {std::move(id), kind, name.getStringValue()},
                token.empty() ? std::nullopt : std::optional{std::move(token)}}};
        });
    if (noRow && warehouseService->count(dbId, ProfileTable::TableName, {}) == 0)
    {
        return std::optional<StoredAccount>{};
    }
    return result;
}

bool AccountDBAccess::saveAccount(const std::string& dbId, const StoredAccount& entry) const
{
    const auto warehouseService = warehouse();
    if (!warehouseService)
    {
        return false;
    }

    return warehouseService->atomicWrite(dbId, [&] {
        const auto existing = warehouseService->count(dbId, ProfileTable::TableName, {});
        if (existing == 1)
        {
            const model::ListsOfWhereCondition accountRow{
                {ProfileTable::AccountIdField, entry.account.id, model::DBOperatorType::Equal}};
            return warehouseService->updateInDatabase(dbId, ProfileTable::TableName,
                {ProfileTable::DisplayNameField, ProfileTable::RefreshTokenField},
                {entry.account.displayName, nullableText(entry.refreshToken)}, accountRow) == 1;
        }
        return existing == 0 && warehouseService->insertIntoDatabase(dbId, ProfileTable::TableName,
            {ProfileTable::AccountIdField, ProfileTable::DisplayNameField, ProfileTable::RefreshTokenField},
            {{entry.account.id, entry.account.displayName, nullableText(entry.refreshToken)}});
    });
}

std::optional<std::string> AccountDBAccess::openAccountDatabase(const AccountId& id, bool createIfMissing) const
{
    const auto db = warehouse();
    const auto client = clientInfo();
    const auto root = client ? utilities::FilePathUtils::pathFromUtf8(client->getAppDataStoragePath()) : std::filesystem::path{};
    if (!db || root.empty() || !isAccountId(id))
    {
        return std::nullopt;
    }

    const auto path = root / "users" / id / "data.db";
    std::error_code error;
    const auto fileStatus = std::filesystem::status(path, error);
    if (fileStatus.type() == std::filesystem::file_type::not_found)
    {
        if (!createIfMissing)
        {
            return std::nullopt;
        }
    }
    else if (error || !std::filesystem::is_regular_file(fileStatus))
    {
        return std::nullopt;
    }

    const auto dbId = "data:" + id;
    model::SqliteDBConfig config(dbId, utilities::FilePathUtils::utf8FromPath(path));
    return db->initializeDB(config, db::schema::userDatabaseTables()) == InitializeDBResult::Failed
        ? std::nullopt : std::optional{dbId};
}

DbCloseResult AccountDBAccess::closeAccountDatabase(const std::string& dbId) const
{
    const auto db = warehouse();
    return db ? db->closeDB(dbId) : DbCloseResult::Failed;
}

std::shared_ptr<IDataWarehouseService> AccountDBAccess::warehouse() const
{
    const auto core = mCoreFramework.lock();
    return core ? core->getService<IDataWarehouseService>().lock() : nullptr;
}

std::shared_ptr<IClientInfoService> AccountDBAccess::clientInfo() const
{
    const auto core = mCoreFramework.lock();
    return core ? core->getService<IClientInfoService>().lock() : nullptr;
}

} // namespace ucf::service
