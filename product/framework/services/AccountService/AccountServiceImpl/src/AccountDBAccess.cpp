#include "AccountDBAccess.h"

#include <algorithm>
#include <filesystem>
#include <utility>

#include <ucf/services/ClientInfoService/IClientInfoService.h>
#include <ucf/services/DataWarehouseSchema/DataWarehouseSchemas.h>
#include <ucf/services/DataWarehouseService/DatabaseConfig.h>
#include <ucf/services/DataWarehouseService/DatabaseDataRecord.h>
#include <ucf/utilities/FilePathUtils/FilePathUtils.h>
#include <ucf/utilities/UUIDUtils/UUIDUtils.h>

namespace ucf::service {
namespace {

using Startup = db::schema::AccountStartupTable;
constexpr int startupSlot = 1;

bool isDataId(const UserDataId& value)
{
    // Use one lowercase directory key on both case-sensitive and case-insensitive filesystems.
    return std::ranges::all_of(value, [](unsigned char c) {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || c == '-';
    }) && utilities::UUIDUtils::isValidUUID(value);
}

} // namespace

AccountDBAccess::AccountDBAccess(framework::ICoreFrameworkWPtr coreFramework)
    : mCoreFramework(std::move(coreFramework))
{
}

std::optional<AccountStartup> AccountDBAccess::loadStartup() const
{
    const auto db = warehouse();
    const auto dbId = sharedDatabaseId();
    if (!db || !dbId)
    {
        return std::nullopt;
    }

    const model::ListsOfWhereCondition slot{{Startup::SlotField, startupSlot, model::DBOperatorType::Equal}};
    if (!db->exists(*dbId, Startup::TableName, slot) &&
        !db->insertIntoDatabase(*dbId, Startup::TableName, {Startup::SlotField}, {{startupSlot}}))
    {
        return std::nullopt;
    }

    std::optional<AccountStartup> result;
    db->fetchFromDatabase(*dbId, Startup::TableName, {Startup::GuestDataIdField, Startup::LastDataIdField, Startup::RefreshTokenField, Startup::GatewayOriginField},
        slot, [&result](const model::DatabaseDataRecords& rows) {
            if (rows.size() != 1)
            {
                return;
            }
            const auto& row = rows.front();
            const auto guest = row.getColumnData(Startup::GuestDataIdField);
            const auto last = row.getColumnData(Startup::LastDataIdField);
            if ((!guest.isNull() && !isDataId(guest.getStringValue())) ||
                (!last.isNull() && !isDataId(last.getStringValue())))
            {
                return;
            }

            std::optional<SavedRefreshCredential> credential;
            auto token = row.getColumnData(Startup::RefreshTokenField).getStringValue();
            auto origin = row.getColumnData(Startup::GatewayOriginField).getStringValue();
            if (!last.isNull() && !token.empty() && !origin.empty())
            {
                credential = SavedRefreshCredential{std::move(token), std::move(origin)};
            }
            result = AccountStartup{
                guest.isNull() ? std::nullopt : std::optional{guest.getStringValue()},
                {last.isNull() ? std::nullopt : std::optional{last.getStringValue()}, std::move(credential)}};
        });
    return result;
}

std::optional<UserDataId> AccountDBAccess::findOrCreateRemoteDataId(const RemoteAccountIdentity& identity) const
{
    using Account = db::schema::RemoteAccountTable;
    const auto db = warehouse();
    const auto dbId = sharedDatabaseId();
    if (!db || !dbId)
    {
        return std::nullopt;
    }

    std::optional<UserDataId> dataId;
    const model::ListsOfWhereCondition user{
        {Account::RemoteUserIdField, identity.userId, model::DBOperatorType::Equal}};
    if (!db->atomicWrite(*dbId, [&] {
            bool existing = false;
            db->fetchFromDatabase(*dbId, Account::TableName, {Account::UserDataIdField}, user,
                [&](const model::DatabaseDataRecords& rows) {
                    if (!rows.empty())
                    {
                        existing = true;
                        auto id = rows.front().getColumnData(Account::UserDataIdField).getStringValue();
                        if (isDataId(id))
                        {
                            dataId = std::move(id);
                        }
                    }
                });
            if (existing)
            {
                return dataId && db->updateInDatabase(*dbId, Account::TableName, {Account::DisplayNameField},
                    {identity.displayName}, user) == 1;
            }
            dataId = utilities::UUIDUtils::generateUUID();
            return db->insertIntoDatabase(*dbId, Account::TableName,
                {Account::RemoteUserIdField, Account::UserDataIdField, Account::DisplayNameField},
                {{identity.userId, *dataId, identity.displayName}});
        }))
    {
        return std::nullopt;
    }
    return dataId;
}

std::optional<RemoteAccountIdentity> AccountDBAccess::findRemoteAccount(const UserDataId& dataId) const
{
    using Account = db::schema::RemoteAccountTable;
    const auto db = warehouse();
    const auto dbId = sharedDatabaseId();
    std::optional<RemoteAccountIdentity> identity;
    if (db && dbId)
    {
        db->fetchFromDatabase(*dbId, Account::TableName, {Account::RemoteUserIdField, Account::DisplayNameField},
            {{Account::UserDataIdField, dataId, model::DBOperatorType::Equal}},
            [&](const model::DatabaseDataRecords& rows) {
                if (rows.size() == 1)
                {
                    const auto userId = rows.front().getColumnData(Account::RemoteUserIdField).getStringValue();
                    if (utilities::UUIDUtils::isValidUUID(userId))
                    {
                        identity = RemoteAccountIdentity{
                            userId, rows.front().getColumnData(Account::DisplayNameField).getStringValue()};
                    }
                }
            });
    }
    return identity;
}

bool AccountDBAccess::saveGuestDataId(const UserDataId& dataId) const
{
    const auto db = warehouse();
    const auto dbId = sharedDatabaseId();
    return db && dbId && db->updateInDatabase(*dbId, Startup::TableName, {Startup::GuestDataIdField}, {dataId},
        {{Startup::SlotField, startupSlot, model::DBOperatorType::Equal}}) == 1;
}

bool AccountDBAccess::saveLastSession(const LastSessionRecord& record) const
{
    const auto db = warehouse();
    const auto dbId = sharedDatabaseId();
    const auto dataId = record.dataId ? model::DatabaseDataValue{*record.dataId} : model::DatabaseDataValue{};
    const auto token = record.credential ? model::DatabaseDataValue{record.credential->token} : model::DatabaseDataValue{};
    const auto origin = record.credential ? model::DatabaseDataValue{record.credential->gatewayOrigin} : model::DatabaseDataValue{};
    return db && dbId && db->updateInDatabase(*dbId, Startup::TableName,
        {Startup::LastDataIdField, Startup::RefreshTokenField, Startup::GatewayOriginField}, {dataId, token, origin},
        {{Startup::SlotField, startupSlot, model::DBOperatorType::Equal}}) == 1;
}

std::optional<std::string> AccountDBAccess::openUserDataDatabase(const UserDataId& dataId, bool createIfMissing) const
{
    const auto db = warehouse();
    const auto root = utilities::FilePathUtils::pathFromUtf8(appDataRoot());
    if (!db || root.empty() || !isDataId(dataId))
    {
        return std::nullopt;
    }

    const auto path = root / "users" / dataId / "data.db";
    std::error_code error;
    if (!createIfMissing && !std::filesystem::is_regular_file(path, error))
    {
        return std::nullopt;
    }

    const auto dbId = "data:" + dataId;
    const model::SqliteDBConfig config(dbId, utilities::FilePathUtils::utf8FromPath(path));
    if (db->initializeDB(config, db::schema::userDatabaseTables()) == InitializeDBResult::Failed)
    {
        return std::nullopt;
    }
    return dbId;
}

DbCloseResult AccountDBAccess::closeUserDataDatabase(const std::string& dbId) const
{
    const auto db = warehouse();
    return db ? db->closeDB(dbId) : DbCloseResult::Failed;
}

std::shared_ptr<IDataWarehouseService> AccountDBAccess::warehouse() const
{
    const auto core = mCoreFramework.lock();
    return core ? core->getService<IDataWarehouseService>().lock() : nullptr;
}

std::optional<std::string> AccountDBAccess::sharedDatabaseId() const
{
    const auto core = mCoreFramework.lock();
    const auto client = core ? core->getService<IClientInfoService>().lock() : nullptr;
    return client ? client->getSharedDatabaseId() : std::nullopt;
}

std::string AccountDBAccess::appDataRoot() const
{
    const auto core = mCoreFramework.lock();
    const auto client = core ? core->getService<IClientInfoService>().lock() : nullptr;
    return client ? client->getAppDataStoragePath() : std::string{};
}

} // namespace ucf::service
