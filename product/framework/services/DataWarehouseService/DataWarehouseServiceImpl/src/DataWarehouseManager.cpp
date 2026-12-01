
#include "DataWarehouseManager.h"

#include <map>
#include <mutex>
#include <algorithm>
#include <functional>
#include <filesystem>
#include <exception>

#include <ucf/infrastructure/DatabaseClient/DatabaseDataValue.h>
#include <ucf/infrastructure/DatabaseClient/DatabaseSchema.h>
#include <ucf/infrastructure/DatabaseClient/DatabaseDataRecord.h>
#include <ucf/infrastructure/DatabaseClient/IDatabaseWrapper.h>
#include <ucf/infrastructure/DatabaseClient/DatabaseFactory.h>
#include <ucf/infrastructure/DatabaseClient/DatabaseConfig.h>

#include <ucf/services/DataWarehouseService/DatabaseConfig.h>
#include <ucf/services/DataWarehouseService/DatabaseDataValue.h>
#include <ucf/services/DataWarehouseService/DatabaseDataRecord.h>
#include <ucf/services/DataWarehouseService/DatabaseTableModel.h>
#include <ucf/utilities/FilePathUtils/FilePathUtils.h>

#include "DataWarehouseServiceLogger.h"

namespace ucf::service::impl{
/////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////
////////////////////Start DataPrivate Logic//////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////
class DataWarehouseManager::DataPrivate
{
public:
    DataPrivate();
    ~DataPrivate();
    InitializeDBResult initializeDB(const model::DBConfig& dbConfig, const std::vector<model::DBTableModel>& tables);
    bool prepareDatabase(const model::DBConfig& dbConfig, const std::vector<model::DBTableModel>& tables);
    bool isDatabaseReady(const std::string& dbId) const;
    bool insertIntoDatabase(const std::string& dbId, const std::string& tableName, const model::DBColumnFields& columnFields, const model::ListOfDBValues& values, const std::source_location location);
    void fetchFromDatabase(const std::string& dbId, const std::string& tableName, const model::DBColumnFields& columnFields, const model::ListsOfWhereCondition& whereConditions, model::DatabaseDataRecordsCallback func, int limit, const std::source_location location);
    int64_t updateInDatabase(const std::string& dbId, const std::string& tableName, const model::DBColumnFields& columnFields, const model::DBDataValues& values, const model::ListsOfWhereCondition& whereConditions, const std::source_location location);
    bool updateBatch(const std::string& dbId, const std::string& tableName, const model::DBColumnFields& keyColumns, const model::DBColumnFields& valueColumns, const model::ListOfDBValues& items, const std::source_location location);
    int64_t deleteFromDatabase(const std::string& dbId, const std::string& tableName, const model::ListsOfWhereCondition& whereConditions, const std::source_location location);
    bool exists(const std::string& dbId, const std::string& tableName, const model::ListsOfWhereCondition& whereConditions);
    int64_t count(const std::string& dbId, const std::string& tableName, const model::ListsOfWhereCondition& whereConditions);
    bool atomicWrite(const std::string& dbId, std::function<bool()> work);

    std::shared_ptr<ucf::infrastructure::database::IDatabaseWrapper> getDBWrapper(const std::string& dbId) const;

private:
    std::shared_ptr<ucf::infrastructure::database::IDatabaseWrapper> openDatabase(
        const model::SqliteDBConfig& dbConfig, const std::vector<model::DBTableModel>& tables) const;
    ucf::infrastructure::database::DatabaseSchemas convertToDatabaseSchemas(const std::vector<model::DBTableModel>& tableModels) const;
    ucf::infrastructure::database::ListOfArguments convertToDatabaseArguments(const model::ListOfDBValues& values) const;
    ucf::infrastructure::database::DatabaseDataValue convertToDatabaseDataValue(const model::DatabaseDataValue& value) const;
    ucf::infrastructure::database::ListsOfWhereCondition convertToDatabaseWhereConditions(const model::ListsOfWhereCondition& conditions) const;
    ucf::infrastructure::database::DBOperatorType convertToDatabaseOperatorType(model::DBOperatorType operatorType) const;

    model::DatabaseDataValue convertFromDatabaseDataValue(const ucf::infrastructure::database::DatabaseDataValue& value) const;
    model::DatabaseDataRecords convertFromDatabaseRecords(const ucf::infrastructure::database::DatabaseDataRecords& records) const;
private:
    std::mutex mInitializationMutex;
    mutable std::mutex mDatabaseMutex;
    std::map<std::string, std::shared_ptr<ucf::infrastructure::database::IDatabaseWrapper>> mDatabaseWrapper;
};

DataWarehouseManager::DataPrivate::DataPrivate()
{
}

DataWarehouseManager::DataPrivate::~DataPrivate()
{
    mDatabaseWrapper.clear();
}

std::shared_ptr<ucf::infrastructure::database::IDatabaseWrapper> DataWarehouseManager::DataPrivate::getDBWrapper(const std::string& dbId) const
{
    std::scoped_lock<std::mutex> loc(mDatabaseMutex);
    if (auto it = mDatabaseWrapper.find(dbId); it != mDatabaseWrapper.end())
    {
        return it->second;
    }
    return nullptr;
}

std::shared_ptr<ucf::infrastructure::database::IDatabaseWrapper>
DataWarehouseManager::DataPrivate::openDatabase(
    const model::SqliteDBConfig& dbConfig, const std::vector<model::DBTableModel>& tables) const
{
    const auto parent = ucf::utilities::FilePathUtils::pathFromUtf8(dbConfig.getDBFilePath()).parent_path();
    if (!parent.empty())
    {
        std::filesystem::create_directories(parent);
    }

    ucf::infrastructure::database::SqliteDatabaseConfig config;
    config.fileName = dbConfig.getDBFilePath();
    config.password = dbConfig.getDBPassword();
    auto wrapper = ucf::infrastructure::database::DatabaseFactory::create(config);
    if (!wrapper || !wrapper->open())
    {
        SERVICE_LOG_ERROR("failed to open database: " << dbConfig.getDBId());
        return {};
    }

    if (!wrapper->createTables(convertToDatabaseSchemas(tables)))
    {
        SERVICE_LOG_ERROR("failed to initialize database schema: " << dbConfig.getDBId());
        wrapper->close();
        return {};
    }
    return wrapper;
}

bool DataWarehouseManager::DataPrivate::isDatabaseReady(const std::string& dbId) const
{
    auto wrapper = getDBWrapper(dbId);
    return wrapper && wrapper->isOpen();
}

InitializeDBResult DataWarehouseManager::DataPrivate::initializeDB(const model::DBConfig& dbConfig, const std::vector<model::DBTableModel>& tables)
{
    std::scoped_lock<std::mutex> initLock(mInitializationMutex);
    const auto dbId = dbConfig.getDBId();
    if (auto existing = getDBWrapper(dbId); existing && existing->isOpen())
    {
        return InitializeDBResult::AlreadyExists;
    }

    const auto* sqliteConfig = dynamic_cast<const model::SqliteDBConfig*>(&dbConfig);
    if (!sqliteConfig)
    {
        SERVICE_LOG_ERROR("initializeDB unsupported db config type, dbId:" << dbId);
        return InitializeDBResult::Failed;
    }

    try
    {
        auto wrapper = openDatabase(*sqliteConfig, tables);
        if (!wrapper)
        {
            return InitializeDBResult::Failed;
        }

        {
            std::scoped_lock<std::mutex> mapLock(mDatabaseMutex);
            mDatabaseWrapper.insert_or_assign(dbId, std::move(wrapper));
        }
        SERVICE_LOG_INFO("database initialized: " << dbId);
        return InitializeDBResult::Created;
    }
    catch (const std::exception& e)
    {
        SERVICE_LOG_ERROR("database initialization failed: " << dbId
            << ", error: " << e.what());
    }
    catch (...)
    {
        SERVICE_LOG_ERROR("database initialization failed: " << dbId
            << ", unknown exception");
    }
    return InitializeDBResult::Failed;
}

bool DataWarehouseManager::DataPrivate::prepareDatabase(
    const model::DBConfig& dbConfig, const std::vector<model::DBTableModel>& tables)
{
    const auto* sqliteConfig = dynamic_cast<const model::SqliteDBConfig*>(&dbConfig);
    if (!sqliteConfig)
    {
        return false;
    }

    std::scoped_lock<std::mutex> initLock(mInitializationMutex);
    const auto dbId = dbConfig.getDBId();
    if (getDBWrapper(dbId))
    {
        return false;
    }

    try
    {
        const auto fileName = sqliteConfig->getDBFilePath();
        if (fileName.empty() || fileName == ":memory:" || fileName.starts_with("file:") ||
            fileName.find('\0') != std::string::npos)
        {
            return false;
        }

        const auto path = ucf::utilities::FilePathUtils::pathFromUtf8(fileName);
        std::error_code statusError;
        const auto status = std::filesystem::symlink_status(path, statusError);
        if (status.type() != std::filesystem::file_type::not_found ||
            (statusError && statusError != std::errc::no_such_file_or_directory))
        {
            return false;
        }

        auto wrapper = openDatabase(*sqliteConfig, tables);
        if (!wrapper)
        {
            return false;
        }
        wrapper->close();
        return true;
    }
    catch (const std::exception& e)
    {
        SERVICE_LOG_ERROR("database preparation failed: " << dbId << ", error: " << e.what());
    }
    catch (...)
    {
        SERVICE_LOG_ERROR("database preparation failed: " << dbId << ", unknown exception");
    }
    return false;
}

ucf::infrastructure::database::DatabaseSchemas DataWarehouseManager::DataPrivate::convertToDatabaseSchemas(const std::vector<model::DBTableModel>& tableModels) const
{
    ucf::infrastructure::database::DatabaseSchemas databaseSchemas;
    std::transform(tableModels.cbegin(), tableModels.cend(), std::back_inserter(databaseSchemas), [](const auto& table) {
        std::vector<ucf::infrastructure::database::DatabaseSchema::Column> columns;
        auto tableColumns = table.columns();
        std::transform(tableColumns.cbegin(), tableColumns.cend(), std::back_inserter(columns), [](const auto& column) {
            return ucf::infrastructure::database::DatabaseSchema::Column{column.mName, column.mAttributes};
        });
        return ucf::infrastructure::database::DatabaseSchema(table.tableName(), columns);
    });
    return databaseSchemas;
}

ucf::infrastructure::database::DatabaseDataValue DataWarehouseManager::DataPrivate::convertToDatabaseDataValue(const model::DatabaseDataValue& value) const
{
    if (value.isNull())
    {
        return ucf::infrastructure::database::DatabaseDataValue{};
    }
    else if (value.holdsType<model::DBSupportedTypes::STRING>())
    {
        return ucf::infrastructure::database::DatabaseDataValue(value.getStringValue());
    }
    else if (value.holdsType<model::DBSupportedTypes::INT>())
    {
        return ucf::infrastructure::database::DatabaseDataValue(value.getIntValue());
    }
    else if (value.holdsType<model::DBSupportedTypes::FLOAT>())
    {
        return ucf::infrastructure::database::DatabaseDataValue(value.getFloatValue());
    }
    else if (value.holdsType<model::DBSupportedTypes::BUFFER>())
    {
        return ucf::infrastructure::database::DatabaseDataValue(value.getBufferValue());
    }
    else
    {
        SERVICE_LOG_WARN("convert data failed");
        return ucf::infrastructure::database::DatabaseDataValue("");
    }
}

ucf::infrastructure::database::ListOfArguments DataWarehouseManager::DataPrivate::convertToDatabaseArguments(const model::ListOfDBValues& values) const
{
    ucf::infrastructure::database::ListOfArguments listOfArguments;
    std::transform(values.cbegin(), values.cend(), std::back_inserter(listOfArguments), [this](const auto& value) {
        ucf::infrastructure::database::Arguments arguments;
        std::transform(value.begin(), value.end(), std::back_inserter(arguments), std::bind_front(&DataWarehouseManager::DataPrivate::convertToDatabaseDataValue, this));
        return arguments;
    });
    return listOfArguments;
}

bool DataWarehouseManager::DataPrivate::insertIntoDatabase(const std::string& dbId, const std::string& tableName, const model::DBColumnFields& columnFields, const model::ListOfDBValues& values, const std::source_location location)
{
    if (auto dbWrapper = getDBWrapper(dbId))
    {
        auto arguments = convertToDatabaseArguments(values);
        if (arguments.empty())
        {
            return true;  // Empty data is considered success
        }
        else if (arguments.size() == 1)
        {
            // Single row - no transaction needed
            return dbWrapper->insertIntoDatabase(tableName, columnFields, arguments[0], location);
        }
        else
        {
            // Multiple rows - use batch insert with transaction
            return dbWrapper->insertBatch(tableName, columnFields, arguments, location);
        }
    }
    SERVICE_LOG_WARN("no db:" << dbId);
    return false;
}

ucf::infrastructure::database::DBOperatorType DataWarehouseManager::DataPrivate::convertToDatabaseOperatorType(model::DBOperatorType operatorType) const
{
    switch (operatorType)
    {
    case model::DBOperatorType::Equal:
        return ucf::infrastructure::database::DBOperatorType::Equal;
    case model::DBOperatorType::Less:
        return ucf::infrastructure::database::DBOperatorType::Less;
    case model::DBOperatorType::Greater:
        return ucf::infrastructure::database::DBOperatorType::Greater;
    case model::DBOperatorType::Match:
        return ucf::infrastructure::database::DBOperatorType::Match;
    case model::DBOperatorType::In:
        return ucf::infrastructure::database::DBOperatorType::In;
    case model::DBOperatorType::NotIn:
        return ucf::infrastructure::database::DBOperatorType::NotIn;
    case model::DBOperatorType::And:
        return ucf::infrastructure::database::DBOperatorType::And;
    case model::DBOperatorType::Like:
        return ucf::infrastructure::database::DBOperatorType::Like;
    case model::DBOperatorType::Not:
        return ucf::infrastructure::database::DBOperatorType::Not;
    case model::DBOperatorType::IsNull:
        return ucf::infrastructure::database::DBOperatorType::IsNull;
    default:
        return ucf::infrastructure::database::DBOperatorType::Equal;
    }
}

ucf::infrastructure::database::ListsOfWhereCondition DataWarehouseManager::DataPrivate::convertToDatabaseWhereConditions(const model::ListsOfWhereCondition& conditions) const
{
    ucf::infrastructure::database::ListsOfWhereCondition dbWhereCondition;

    std::transform(conditions.cbegin(), conditions.cend(), std::back_inserter(dbWhereCondition), [this](const auto& condition){
        return std::make_tuple(std::get<0>(condition), convertToDatabaseDataValue(std::get<1>(condition)), convertToDatabaseOperatorType(std::get<2>(condition)));
    });
    return dbWhereCondition;
}

model::DatabaseDataValue DataWarehouseManager::DataPrivate::convertFromDatabaseDataValue(const ucf::infrastructure::database::DatabaseDataValue& value) const
{
    if (value.isNull())
    {
        return model::DatabaseDataValue{};
    }
    else if (value.holdsType<ucf::infrastructure::database::DBSupportedTypes::STRING>())
    {
        return model::DatabaseDataValue(value.getStringValue());
    }
    else if (value.holdsType<ucf::infrastructure::database::DBSupportedTypes::INT>())
    {
        return model::DatabaseDataValue(value.getIntValue());
    }
    else if (value.holdsType<ucf::infrastructure::database::DBSupportedTypes::FLOAT>())
    {
        return model::DatabaseDataValue(value.getFloatValue());
    }
    else if (value.holdsType<ucf::infrastructure::database::DBSupportedTypes::BLOB>())
    {
        return model::DatabaseDataValue(value.getBufferValue());
    }
    else
    {
        SERVICE_LOG_WARN("convert data failed");
        return model::DatabaseDataValue("");
    }
}

model::DatabaseDataRecords DataWarehouseManager::DataPrivate::convertFromDatabaseRecords(const ucf::infrastructure::database::DatabaseDataRecords& records) const
{
    model::DatabaseDataRecords resultRecords;
    std::transform(records.cbegin(), records.cend(), std::back_inserter(resultRecords), [this](const auto& dbRecord){
        model::DatabaseDataRecord modelRecord;
        for (const auto&[columnName, columnData]: dbRecord.getData() )
        {
            modelRecord.addColumnData(columnName, convertFromDatabaseDataValue(columnData));
        }

        return modelRecord;
    });
    return resultRecords;
}

void DataWarehouseManager::DataPrivate::fetchFromDatabase(const std::string& dbId, const std::string& tableName, const model::DBColumnFields& columnFields, const model::ListsOfWhereCondition& whereConditions, model::DatabaseDataRecordsCallback func, int limit, const std::source_location location)
{
    if (auto dbWrapper = getDBWrapper(dbId))
    {
        ucf::infrastructure::database::ListsOfWhereCondition dbQueryConditions = convertToDatabaseWhereConditions(whereConditions);
        ucf::infrastructure::database::DatabaseDataRecordsCallback dbWrapperCallback= [func, this](const ucf::infrastructure::database::DatabaseDataRecords& dbRecords){
            func(convertFromDatabaseRecords(dbRecords));
        };
        dbWrapper->fetchFromDatabase(tableName, columnFields, dbQueryConditions, dbWrapperCallback, limit, location);
    }
    else
    {
        SERVICE_LOG_WARN("no db:" << dbId);
        func({});
    }

}

int64_t DataWarehouseManager::DataPrivate::updateInDatabase(const std::string& dbId, const std::string& tableName, const model::DBColumnFields& columnFields, const model::DBDataValues& values, const model::ListsOfWhereCondition& whereConditions, const std::source_location location)
{
    if (auto dbWrapper = getDBWrapper(dbId))
    {
        ucf::infrastructure::database::Arguments dbValues;
        std::transform(values.cbegin(), values.cend(), std::back_inserter(dbValues),
            std::bind_front(&DataWarehouseManager::DataPrivate::convertToDatabaseDataValue, this));
        ucf::infrastructure::database::ListsOfWhereCondition dbConditions = convertToDatabaseWhereConditions(whereConditions);
        return dbWrapper->updateInDatabase(tableName, columnFields, dbValues, dbConditions, location);
    }
    SERVICE_LOG_WARN("no db:" << dbId);
    return -1;
}

bool DataWarehouseManager::DataPrivate::updateBatch(const std::string& dbId, const std::string& tableName, const model::DBColumnFields& keyColumns, const model::DBColumnFields& valueColumns, const model::ListOfDBValues& items, const std::source_location location)
{
    if (auto dbWrapper = getDBWrapper(dbId))
    {
        auto dbItems = convertToDatabaseArguments(items);
        return dbWrapper->updateBatch(tableName, keyColumns, valueColumns, dbItems, location);
    }
    SERVICE_LOG_WARN("no db:" << dbId);
    return false;
}

int64_t DataWarehouseManager::DataPrivate::deleteFromDatabase(const std::string& dbId, const std::string& tableName, const model::ListsOfWhereCondition& whereConditions, const std::source_location location)
{
    if (auto dbWrapper = getDBWrapper(dbId))
    {
        ucf::infrastructure::database::ListsOfWhereCondition dbConditions = convertToDatabaseWhereConditions(whereConditions);
        return dbWrapper->deleteFromDatabase(tableName, dbConditions, location);
    }
    SERVICE_LOG_WARN("no db:" << dbId);
    return -1;
}

bool DataWarehouseManager::DataPrivate::exists(const std::string& dbId, const std::string& tableName, const model::ListsOfWhereCondition& whereConditions)
{
    if (auto dbWrapper = getDBWrapper(dbId))
    {
        ucf::infrastructure::database::ListsOfWhereCondition dbConditions = convertToDatabaseWhereConditions(whereConditions);
        return dbWrapper->exists(tableName, dbConditions);
    }
    SERVICE_LOG_WARN("no db:" << dbId);
    return false;
}

int64_t DataWarehouseManager::DataPrivate::count(const std::string& dbId, const std::string& tableName, const model::ListsOfWhereCondition& whereConditions)
{
    if (auto dbWrapper = getDBWrapper(dbId))
    {
        ucf::infrastructure::database::ListsOfWhereCondition dbConditions = convertToDatabaseWhereConditions(whereConditions);
        return dbWrapper->count(tableName, dbConditions);
    }
    SERVICE_LOG_WARN("no db:" << dbId);
    return -1;
}

bool DataWarehouseManager::DataPrivate::atomicWrite(const std::string& dbId, std::function<bool()> work)
{
    if (!work)
    {
        SERVICE_LOG_WARN("atomicWrite called with null work, dbId:" << dbId);
        return false;
    }
    auto wrapper = getDBWrapper(dbId);
    if (!wrapper)
    {
        SERVICE_LOG_WARN("atomicWrite no db:" << dbId);
        return false;
    }
    return wrapper->executeInSavepoint(std::move(work));
}
/////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////
////////////////////Finish DataPrivate Logic//////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////


/////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////
////////////////////Start DataWarehouseManager Logic//////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////
DataWarehouseManager::DataWarehouseManager()
    : mDataPrivate(std::make_unique<DataWarehouseManager::DataPrivate>())
{
    SERVICE_LOG_DEBUG("DataWarehouseManager constructed, address: " << this);
}

DataWarehouseManager::~DataWarehouseManager()
{
    SERVICE_LOG_DEBUG("DataWarehouseManager destroying, address: " << this);
}

InitializeDBResult DataWarehouseManager::initializeDB(const model::DBConfig& dbConfig, const std::vector<model::DBTableModel>& tables)
{
    return mDataPrivate->initializeDB(dbConfig, tables);
}

bool DataWarehouseManager::prepareDatabase(const model::DBConfig& dbConfig, const std::vector<model::DBTableModel>& tables)
{
    return mDataPrivate->prepareDatabase(dbConfig, tables);
}

bool DataWarehouseManager::isDatabaseReady(const std::string& dbId) const
{
    return mDataPrivate->isDatabaseReady(dbId);
}

bool DataWarehouseManager::insertIntoDatabase(const std::string& dbId, const std::string& tableName, const model::DBColumnFields& columnFields, const model::ListOfDBValues& values, const std::source_location location)
{
    for (const auto& value: values)
    {
        if (columnFields.size() != value.size())
        {
            SERVICE_LOG_WARN("insert data but column fields size not matched, dbId" << dbId);
            return false;
        }
    }

    return mDataPrivate->insertIntoDatabase(dbId, tableName, columnFields, values, location);
}

void DataWarehouseManager::fetchFromDatabase(const std::string& dbId, const std::string& tableName, const model::DBColumnFields& columnFields, const model::ListsOfWhereCondition& whereConditions, model::DatabaseDataRecordsCallback func, int limit, const std::source_location location)
{
    if (dbId.empty() || tableName.empty())
    {
        SERVICE_LOG_WARN("wrong fetch param, dbId" << dbId << ", tableName: " << tableName);
        func({});
        return;
    }
    mDataPrivate->fetchFromDatabase(dbId, tableName, columnFields, whereConditions, func, limit, location);
}

int64_t DataWarehouseManager::updateInDatabase(const std::string& dbId, const std::string& tableName, const model::DBColumnFields& columnFields, const model::DBDataValues& values, const model::ListsOfWhereCondition& whereConditions, const std::source_location location)
{
    if (dbId.empty() || tableName.empty())
    {
        SERVICE_LOG_WARN("wrong update param, dbId" << dbId << ", tableName: " << tableName);
        return -1;
    }
    if (columnFields.size() != values.size())
    {
        SERVICE_LOG_WARN("update data but column fields size not matched, dbId" << dbId);
        return -1;
    }
    return mDataPrivate->updateInDatabase(dbId, tableName, columnFields, values, whereConditions, location);
}

bool DataWarehouseManager::updateBatch(const std::string& dbId, const std::string& tableName, const model::DBColumnFields& keyColumns, const model::DBColumnFields& valueColumns, const model::ListOfDBValues& items, const std::source_location location)
{
    if (dbId.empty() || tableName.empty())
    {
        SERVICE_LOG_WARN("wrong updateBatch param, dbId" << dbId << ", tableName: " << tableName);
        return false;
    }
    if (keyColumns.empty() || valueColumns.empty())
    {
        SERVICE_LOG_WARN("updateBatch with empty columns, dbId" << dbId);
        return false;
    }
    size_t expectedSize = keyColumns.size() + valueColumns.size();
    for (const auto& item : items)
    {
        if (item.size() != expectedSize)
        {
            SERVICE_LOG_WARN("updateBatch item size mismatch, expected: " << expectedSize << ", got: " << item.size() << ", dbId: " << dbId);
            return false;
        }
    }
    return mDataPrivate->updateBatch(dbId, tableName, keyColumns, valueColumns, items, location);
}

int64_t DataWarehouseManager::deleteFromDatabase(const std::string& dbId, const std::string& tableName, const model::ListsOfWhereCondition& whereConditions, const std::source_location location)
{
    if (dbId.empty() || tableName.empty())
    {
        SERVICE_LOG_WARN("wrong delete param, dbId" << dbId << ", tableName: " << tableName);
        return -1;
    }
    return mDataPrivate->deleteFromDatabase(dbId, tableName, whereConditions, location);
}

bool DataWarehouseManager::exists(const std::string& dbId, const std::string& tableName, const model::ListsOfWhereCondition& whereConditions)
{
    if (dbId.empty() || tableName.empty())
    {
        SERVICE_LOG_WARN("wrong exists param, dbId" << dbId << ", tableName: " << tableName);
        return false;
    }
    return mDataPrivate->exists(dbId, tableName, whereConditions);
}

int64_t DataWarehouseManager::count(const std::string& dbId, const std::string& tableName, const model::ListsOfWhereCondition& whereConditions)
{
    if (dbId.empty() || tableName.empty())
    {
        SERVICE_LOG_WARN("wrong count param, dbId" << dbId << ", tableName: " << tableName);
        return -1;
    }
    return mDataPrivate->count(dbId, tableName, whereConditions);
}

bool DataWarehouseManager::atomicWrite(const std::string& dbId, std::function<bool()> work)
{
    if (dbId.empty())
    {
        SERVICE_LOG_WARN("atomicWrite called with empty dbId");
        return false;
    }
    return mDataPrivate->atomicWrite(dbId, std::move(work));
}
/////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////
////////////////////Finish DataWarehouseManager Logic//////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////
}
