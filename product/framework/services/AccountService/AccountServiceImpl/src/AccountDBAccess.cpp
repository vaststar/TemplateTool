#include "AccountDBAccess.h"

#include <utility>

#include <ucf/CoreFramework/ICoreFramework.h>
#include <ucf/services/ClientInfoService/IClientInfoService.h>
#include <ucf/services/DataWarehouseSchema/DataWarehouseSchemas.h>
#include <ucf/services/DataWarehouseService/DatabaseConfig.h>
#include <ucf/services/DataWarehouseService/DatabaseDataRecord.h>
#include <ucf/services/DataWarehouseService/DatabaseDataValue.h>
#include <ucf/services/DataWarehouseService/IDataWarehouseService.h>
#include <ucf/utilities/FilePathUtils/FilePathUtils.h>

namespace ucf::service {
namespace {

using Table = db::schema::LocalAccountTable;

const model::DBColumnFields AccountColumns{Table::IdField, Table::DisplayNameField};

model::ListsOfWhereCondition accountIdIs(const std::string& accountId)
{
    return {{Table::IdField, accountId, model::DBOperatorType::Equal}};
}

} // namespace

AccountDBAccess::AccountDBAccess(framework::ICoreFrameworkWPtr coreFramework)
    : mCoreFramework(std::move(coreFramework))
{
}

std::optional<AccountDBAccess::Registry> AccountDBAccess::registry() const
{
    const auto core = mCoreFramework.lock();
    if (!core)
    {
        return std::nullopt;
    }
    const auto client = core->getService<IClientInfoService>().lock();
    auto warehouse = core->getService<IDataWarehouseService>().lock();
    if (!client || !warehouse)
    {
        return std::nullopt;
    }
    auto dbId = client->getSharedDBConfig().getDBId();
    if (dbId.empty() || !warehouse->isDatabaseReady(dbId))
    {
        return std::nullopt;
    }
    return Registry{std::move(warehouse), std::move(dbId)};
}

std::optional<std::vector<model::Account>> AccountDBAccess::list() const
{
    const auto storage = registry();
    if (!storage)
    {
        return std::nullopt;
    }

    const auto& [warehouse, dbId] = *storage;
    std::vector<model::Account> accounts;
    const auto read = warehouse->atomicWrite(dbId, [&] {
        // Warehouse fetches report failures as empty results. Count and fetch use one snapshot.
        const auto count = warehouse->count(dbId, Table::TableName, {});
        if (count <= 0)
        {
            return count == 0;
        }
        warehouse->fetchFromDatabase(dbId, Table::TableName, AccountColumns, {},
            [&accounts](const auto& rows) {
                accounts.reserve(rows.size());
                for (const auto& row : rows)
                {
                    accounts.push_back({
                        row.getColumnData(Table::IdField).getStringValue(),
                        row.getColumnData(Table::DisplayNameField).getStringValue()
                    });
                }
            });
        return accounts.size() == static_cast<std::size_t>(count);
    });
    if (!read)
    {
        return std::nullopt;
    }
    return accounts;
}

std::optional<bool> AccountDBAccess::contains(const std::string& accountId) const
{
    const auto storage = registry();
    if (!storage)
    {
        return std::nullopt;
    }
    const auto& [warehouse, dbId] = *storage;
    const auto count = warehouse->count(dbId, Table::TableName, accountIdIs(accountId));
    if (count < 0)
    {
        return std::nullopt;
    }
    return count != 0;
}

bool AccountDBAccess::insert(const model::Account& account) const
{
    const auto storage = registry();
    if (!storage)
    {
        return false;
    }
    const auto& [warehouse, dbId] = *storage;
    return warehouse->atomicWrite(dbId, [&] {
        // The warehouse insert replaces conflicting rows. Creation must never overwrite an account.
        return warehouse->count(dbId, Table::TableName, accountIdIs(account.accountId)) == 0
            && warehouse->insertIntoDatabase(dbId, Table::TableName, AccountColumns,
                                            {{account.accountId, account.displayName}});
    });
}

bool AccountDBAccess::rename(const std::string& accountId, const std::string& displayName) const
{
    const auto storage = registry();
    if (!storage)
    {
        return false;
    }
    const auto& [warehouse, dbId] = *storage;
    return warehouse->updateInDatabase(dbId, Table::TableName, {Table::DisplayNameField},
                                       {displayName}, accountIdIs(accountId)) == 1;
}

std::filesystem::path AccountDBAccess::profilesDirectory() const
{
    const auto core = mCoreFramework.lock();
    if (!core)
    {
        return {};
    }
    const auto client = core->getService<IClientInfoService>().lock();
    if (!client)
    {
        return {};
    }
    const auto appData = client->getAppDataStoragePath();
    if (appData.empty())
    {
        return {};
    }
    return utilities::FilePathUtils::pathFromUtf8(appData) / "profiles";
}

bool AccountDBAccess::prepareUserDatabase(const std::string& accountId,
                                          const std::filesystem::path& filePath) const
{
    const auto core = mCoreFramework.lock();
    if (!core)
    {
        return false;
    }
    const auto warehouse = core->getService<IDataWarehouseService>().lock();
    if (!warehouse)
    {
        return false;
    }

    const model::SqliteDBConfig config("user:" + accountId, utilities::FilePathUtils::utf8FromPath(filePath));
    return warehouse->prepareDatabase(config, {
        db::schema::UserContactTable{},
        db::schema::PersonContactTable{},
        db::schema::GroupContactTable{},
        db::schema::DepartmentGroupTable{},
        db::schema::TeamGroupTable{},
        db::schema::FolderGroupTable{},
        db::schema::ContactRelationTable{},
        db::schema::ChatGroupTable{},
        db::schema::ChatConversationTable{},
        db::schema::ChatDirectoryRelationTable{},
        db::schema::ChatMessageTable{}
    });
}

} // namespace ucf::service
