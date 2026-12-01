#include <sstream>
#include <algorithm>
#include <atomic>
#include <exception>
#include <numeric>
#include <mutex>
#include <set>

#include <sqlite3.h>

#include <ucf/infrastructure/DatabaseClient/DatabaseDataValue.h>
#include <ucf/infrastructure/DatabaseClient/DatabaseSchema.h>
#include <ucf/infrastructure/DatabaseClient/DatabaseDataRecord.h>

#include "SqliteWrapper/SqliteDatabaseWrapper.h"
#include "DatabaseClientLogger.h"

namespace ucf::infrastructure::database{
namespace {

using StatementPtr = std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)>;

std::string nextSavepointName()
{
    static std::atomic<uint64_t> counter{0};
    return "sp_atomic_" + std::to_string(counter.fetch_add(1));
}

} // namespace
/////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////
////////////////////Start DataPrivate Logic//////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////

class SqliteDatabaseWrapper::DataPrivate
{
public:
    explicit DataPrivate(const SqliteDatabaseConfig& config);
    bool openDatabase();
    void closeDatabase();
    bool isOpen();
    bool execute(const std::string& commandStr);
    bool prepareStatement(const std::string& statement, sqlite3_stmt** ppStmt);
    bool bindDBType(sqlite3_stmt* statement, const DatabaseDataValue& value, int index);
    void extractResultsFromStatement(sqlite3_stmt* statement, DatabaseDataRecords& result);
    void invalidateConnectionNoexcept() noexcept;

    class SavepointGuard final
    {
    public:
        SavepointGuard(DataPrivate& owner, const std::string& name)
            : mOwner(owner)
            , mCreateCommand("SAVEPOINT " + name)
            , mRollbackCommand("ROLLBACK TO SAVEPOINT " + name)
            , mReleaseCommand("RELEASE SAVEPOINT " + name)
            , mActive(mOwner.execute(mCreateCommand))
        {
        }

        ~SavepointGuard() noexcept
        {
            if (!mActive) return;
            mActive = false;
            try
            {
                // Never RELEASE modifications when ROLLBACK TO failed.
                if (mOwner.execute(mRollbackCommand)
                    && mOwner.execute(mReleaseCommand))
                {
                    return;
                }
                DBCLIENT_LOG_ERROR("Savepoint cleanup failed; closing connection");
            }
            catch (...)
            {
            }
            mOwner.invalidateConnectionNoexcept();
        }

        SavepointGuard(const SavepointGuard&) = delete;
        SavepointGuard& operator=(const SavepointGuard&) = delete;

        bool isActive() const noexcept { return mActive; }

        bool release()
        {
            if (!mActive || !mOwner.execute(mReleaseCommand)) return false;
            mActive = false;
            return true;
        }

    private:
        DataPrivate& mOwner;
        std::string mCreateCommand;
        std::string mRollbackCommand;
        std::string mReleaseCommand;
        bool mActive;
    };

private:
    mutable std::mutex mDatabaseMutex;  // Thread safety for database access
    SqliteDatabaseConfig mDatabaseConfig;
    sqlite3* mDatabase;
};

SqliteDatabaseWrapper::DataPrivate::DataPrivate(const SqliteDatabaseConfig& config)
    : mDatabaseConfig(config)
    , mDatabase(nullptr)
{
}

bool SqliteDatabaseWrapper::DataPrivate::openDatabase()
{
    std::lock_guard<std::mutex> lock(mDatabaseMutex);

    if (mDatabase)
    {
        DBCLIENT_LOG_WARN(
            "Database open skipped: database is already open, databasePath: "
            << mDatabaseConfig.fileName);
        return true;
    }

    // Use FULLMUTEX for thread safety within SQLite itself
    int flags = SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX;
    int result = sqlite3_open_v2(mDatabaseConfig.fileName.c_str(), &mDatabase, flags, nullptr);

    if (SQLITE_OK != result)
    {
        std::string errorMsg = mDatabase ? sqlite3_errmsg(mDatabase) : "unknown error";
        DBCLIENT_LOG_ERROR(
            "Database open failed, databasePath: " << mDatabaseConfig.fileName
            << ", errorCode: " << result
            << ", error: " << errorMsg);
        if (mDatabase)
        {
            sqlite3_close(mDatabase);
            mDatabase = nullptr;
        }
        return false;
    }

    DBCLIENT_LOG_INFO(
        "Database open succeeded, databasePath: "
        << mDatabaseConfig.fileName);

    // Enable WAL mode for better concurrency
    char* sqlError = nullptr;
    if (SQLITE_OK != sqlite3_exec(mDatabase, "PRAGMA journal_mode=WAL", nullptr, nullptr, &sqlError))
    {
        DBCLIENT_LOG_WARN(
            "SQLite WAL mode enable failed, databasePath: "
            << mDatabaseConfig.fileName
            << ", error: "
            << (sqlError ? sqlError : "unknown"));
        if (sqlError) sqlite3_free(sqlError);
    }
    else
    {
        DBCLIENT_LOG_DEBUG(
            "SQLite WAL mode enabled, databasePath: "
            << mDatabaseConfig.fileName);
    }

    // Set synchronous mode for performance/safety balance
    if (SQLITE_OK != sqlite3_exec(mDatabase, "PRAGMA synchronous=NORMAL", nullptr, nullptr, &sqlError))
    {
        DBCLIENT_LOG_WARN(
            "SQLite synchronous mode configuration failed, databasePath: "
            << mDatabaseConfig.fileName
            << ", error: "
            << (sqlError ? sqlError : "unknown"));
        if (sqlError) sqlite3_free(sqlError);
    }

    return true;
}

void SqliteDatabaseWrapper::DataPrivate::closeDatabase()
{
    std::lock_guard<std::mutex> lock(mDatabaseMutex);

    if (mDatabase)
    {
        int result = sqlite3_close(mDatabase);
        if (SQLITE_OK != result)
        {
            DBCLIENT_LOG_WARN(
                "Database close failed, databasePath: "
                << mDatabaseConfig.fileName
                << ", errorCode: " << result);
            return;
        }

        mDatabase = nullptr;
        DBCLIENT_LOG_INFO(
            "Database close succeeded, databasePath: "
            << mDatabaseConfig.fileName);
    }
}

void SqliteDatabaseWrapper::DataPrivate::invalidateConnectionNoexcept() noexcept
{
    std::lock_guard<std::mutex> lock(mDatabaseMutex);
    auto* database = mDatabase;
    mDatabase = nullptr;
    if (database)
    {
        // Outstanding statements finalize via RAII; pending writes roll back.
        sqlite3_close_v2(database);
    }
}

bool SqliteDatabaseWrapper::DataPrivate::isOpen()
{
    std::lock_guard<std::mutex> lock(mDatabaseMutex);
    return nullptr != mDatabase;
}

bool SqliteDatabaseWrapper::DataPrivate::execute(const std::string& commandStr)
{
    std::lock_guard<std::mutex> lock(mDatabaseMutex);

    if (!mDatabase)
    {
        DBCLIENT_LOG_ERROR("execute failed: database not open");
        return false;
    }

    char* sqlError = nullptr;
    int result = sqlite3_exec(mDatabase, commandStr.c_str(), nullptr, nullptr, &sqlError);
    if (SQLITE_OK != result)
    {
        std::string errorMessage = sqlError ? sqlError : "unknown error";
        if (sqlError) sqlite3_free(sqlError);
        DBCLIENT_LOG_ERROR(
            "Database command execution failed, databasePath: "
            << mDatabaseConfig.fileName
            << ", resultCode: " << result
            << ", error: " << errorMessage
            << ", sql: " << commandStr.substr(0, 100));
        return false;
    }
    return true;
}

bool SqliteDatabaseWrapper::DataPrivate::prepareStatement(const std::string& statement, sqlite3_stmt** ppStmt)
{
    std::lock_guard<std::mutex> lock(mDatabaseMutex);

    if (!mDatabase)
    {
        DBCLIENT_LOG_ERROR("prepareStatement failed: database not open");
        return false;
    }

    int result = sqlite3_prepare_v2(mDatabase, statement.c_str(), static_cast<int>(statement.size()), ppStmt, nullptr);
    if (SQLITE_OK != result)
    {
        DBCLIENT_LOG_ERROR("prepare statement failed, error code: " << result
                          << ", error: " << sqlite3_errmsg(mDatabase)
                          << ", sql: " << statement.substr(0, 100));
        return false;
    }
    return true;
}

bool SqliteDatabaseWrapper::DataPrivate::bindDBType(sqlite3_stmt* statement, const DatabaseDataValue& value, int index)
{
    // Handle NULL type first
    if (value.isNull())
    {
        if (auto result = sqlite3_bind_null(statement, index); SQLITE_OK == result)
        {
            return true;
        }
        else
        {
            DBCLIENT_LOG_ERROR("db bind null failed, error code: " << result);
            return false;
        }
    }

    if (value.holdsType<DBSupportedTypes::STRING>())
    {
        const auto str = value.getStringValue();
        if (auto result = sqlite3_bind_text(statement, index, str.c_str(), static_cast<int>(str.size()), SQLITE_TRANSIENT);  SQLITE_OK == result)
        {
            return true;
        }
        else
        {
            DBCLIENT_LOG_WARN("db bind text failed, error code: " << result);
            return false;
        }
    }
    else if(value.holdsType<DBSupportedTypes::INT>())
    {
        if (auto result = sqlite3_bind_int64(statement, index, value.getIntValue()); SQLITE_OK == result)
        {
            return true;
        }
        else
        {
            DBCLIENT_LOG_WARN("db bind int failed, error code: " << result);
            return false;
        }
    }
    else if(value.holdsType<DBSupportedTypes::FLOAT>())
    {
        if (auto result = sqlite3_bind_double(statement, index, static_cast<double>(value.getFloatValue()));  SQLITE_OK == result)
        {
            return true;
        }
        else
        {
            DBCLIENT_LOG_WARN("db bind float failed, error code: " << result);
            return false;
        }
    }
    else if(value.holdsType<DBSupportedTypes::BLOB>())
    {
        const auto bufferData = value.getBufferValue();
        if (bufferData.empty())
        {
            if (auto result = sqlite3_bind_blob(statement, index, nullptr, 0, SQLITE_STATIC); SQLITE_OK == result)
            {
                return true;
            }
            else
            {
                DBCLIENT_LOG_WARN("db empty blob failed, error code: " << result);
                return false;
            }
        }
        else
        {
            // Use SQLITE_TRANSIENT to let SQLite copy the data, avoiding dangling pointer
            if (auto result = sqlite3_bind_blob(statement, index, bufferData.data(), static_cast<int>(bufferData.size()), SQLITE_TRANSIENT); SQLITE_OK == result)
            {
                return true;
            }
            else
            {
                DBCLIENT_LOG_WARN("db blob failed, error code: " << result);
                return false;
            }
        }
    }
    DBCLIENT_LOG_WARN("db bind text failed");
    return false;
}

void SqliteDatabaseWrapper::DataPrivate::extractResultsFromStatement(sqlite3_stmt* statement, DatabaseDataRecords& result)
{
    while (SQLITE_ROW == sqlite3_step(statement))
    {
        int numberOfColumns = sqlite3_data_count(statement);
        DatabaseDataRecord oneRowResult;
        for (int i = 0; i < numberOfColumns; ++i)
        {
            std::string columnName = sqlite3_column_name(statement, i);
            int columnType = sqlite3_column_type(statement, i);
            switch (columnType)
            {
            case SQLITE_TEXT:
            {
                const unsigned char* columnText = sqlite3_column_text(statement, i);
                const char* columnTextChar = (columnText == nullptr) ? "NULL" : reinterpret_cast<const char*>(columnText);
                oneRowResult.addColumnData(columnName, columnTextChar);
            }
                break;
            case SQLITE_INTEGER:
            {
                oneRowResult.addColumnData(columnName, sqlite3_column_int64(statement, i));
            }
                break;
            case SQLITE_BLOB:
            {
                unsigned char* blob = (unsigned char*)sqlite3_column_blob(statement, i);
                int size = sqlite3_column_bytes(statement, i);
                if (blob != nullptr && size > 0)
                {
                    oneRowResult.addColumnData(columnName, DBSupportedTypes::BLOB(blob, blob + size));
                }
                else
                {
                    DBCLIENT_LOG_WARN("Blob seems to be invalid when reading back from the DB.");
                    oneRowResult.addColumnData(columnName, DBSupportedTypes::BLOB());
                }
            }
                break;
            case SQLITE_FLOAT:
            {
                oneRowResult.addColumnData(columnName, static_cast<float>(sqlite3_column_double(statement, i)));
            }
                break;
            case SQLITE_NULL:
            {
                oneRowResult.addColumnData(columnName, DatabaseDataValue{});
            }
                break;
            default:
            {
                DBCLIENT_LOG_WARN("Invalid column type found: " << columnType);
                oneRowResult.addColumnData(columnName, ""); // fall back to empty string
            }
                break;
            }
        }
        result.emplace_back(std::move(oneRowResult));
    }
}
/////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////
////////////////////Finish DataPrivate Logic//////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////

/////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////
////////////////////Start SqliteDatabaseWrapper Logic//////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////
SqliteDatabaseWrapper::SqliteDatabaseWrapper(const SqliteDatabaseConfig& config)
    : mDataPrivate(std::make_unique<SqliteDatabaseWrapper::DataPrivate>(config))
{
    DBCLIENT_LOG_DEBUG(
        "SqliteDatabaseWrapper constructed, address: "
        << this);
}

SqliteDatabaseWrapper::~SqliteDatabaseWrapper()
{
    DBCLIENT_LOG_DEBUG(
        "SqliteDatabaseWrapper destroying, address: "
        << this);
    try
    {
        close();
    }
    catch(const std::exception& e)
    {
        DBCLIENT_LOG_ERROR("close db exception: " << e.what());
    }
    catch(...)
    {
        DBCLIENT_LOG_ERROR("close db unknown exception");
    }

    // At destruction, let SQLite release the connection when outstanding statements finish.
    mDataPrivate->invalidateConnectionNoexcept();

    DBCLIENT_LOG_DEBUG(
        "SqliteDatabaseWrapper destructor body finished, address: "
        << this);
}

bool SqliteDatabaseWrapper::open()
{
    std::lock_guard<std::recursive_mutex> lock(mOperationMutex);
    return mDataPrivate->openDatabase();
}

void SqliteDatabaseWrapper::close()
{
    std::lock_guard<std::recursive_mutex> lock(mOperationMutex);
    mDataPrivate->closeDatabase();
}

bool SqliteDatabaseWrapper::isOpen()
{
    std::lock_guard<std::recursive_mutex> lock(mOperationMutex);
    return mDataPrivate->isOpen();
}

bool SqliteDatabaseWrapper::executeInSavepoint(std::function<bool()> work)
{
    std::lock_guard<std::recursive_mutex> lock(mOperationMutex);
    if (!work)
    {
        DBCLIENT_LOG_WARN("executeInSavepoint: null work callable");
        return false;
    }

    try
    {
        DataPrivate::SavepointGuard savepoint(*mDataPrivate, nextSavepointName());
        if (!savepoint.isActive()) return false;
        return work() && savepoint.release();
    }
    catch (const std::exception& e)
    {
        DBCLIENT_LOG_ERROR("executeInSavepoint: work failed: " << e.what());
    }
    catch (...)
    {
        DBCLIENT_LOG_ERROR("executeInSavepoint: unknown exception");
    }
    return false;
}

bool SqliteDatabaseWrapper::createTables(const DatabaseSchemas& tableSchemas)
{
    return executeInSavepoint([&]() {
        for (const auto& tableInfo : tableSchemas)
        {
            const auto sql = "CREATE TABLE IF NOT EXISTS "
                + tableInfo.tableName() + tableInfo.schema();
            if (!mDataPrivate->execute(sql) || !reconcileColumns(tableInfo))
            {
                return false;
            }
        }
        return true;
    });
}

bool SqliteDatabaseWrapper::reconcileColumns(const DatabaseSchema& tableSchema)
{
    const auto sql = "PRAGMA table_info(" + tableSchema.tableName() + ")";
    sqlite3_stmt* rawStatement = nullptr;
    if (!mDataPrivate->prepareStatement(sql, &rawStatement)) return false;
    StatementPtr statement(rawStatement, &sqlite3_finalize);

    std::set<std::string> existingColumns;
    int stepResult = SQLITE_OK;
    while ((stepResult = sqlite3_step(statement.get())) == SQLITE_ROW)
    {
        const auto* name = reinterpret_cast<const char*>(
            sqlite3_column_text(statement.get(), 1));
        if (name) existingColumns.insert(name);
    }

    const int finalizeResult = sqlite3_finalize(statement.release());
    if (stepResult != SQLITE_DONE || finalizeResult != SQLITE_OK
        || existingColumns.empty())
    {
        DBCLIENT_LOG_ERROR("Schema inspection failed: " << tableSchema.tableName());
        return false;
    }

    for (const auto& col : tableSchema.columns())
    {
        if (existingColumns.find(col.mName) == existingColumns.end())
        {
            const auto alter = "ALTER TABLE " + tableSchema.tableName()
                + " ADD COLUMN " + col.mName + " " + col.mAttributes;
            DBCLIENT_LOG_INFO("Schema migration: adding column "
                << col.mName << " to table " << tableSchema.tableName());
            if (!mDataPrivate->execute(alter)) return false;
        }
    }
    return true;
}

bool SqliteDatabaseWrapper::insertIntoDatabase(const std::string& tableName, const Columns& columns, const Arguments& arguments, const std::source_location location)
{
    std::lock_guard<std::recursive_mutex> lock(mOperationMutex);
    DBCLIENT_LOG_DEBUG("insert single row into table: " << tableName << ", from: "
              << location.file_name() << '('
              << location.line() << ':'
              << location.column() << ") `"
              << location.function_name());

    if (columns.empty() || arguments.empty())
    {
        DBCLIENT_LOG_WARN("insert empty data into table: " << tableName);
        return false;
    }

    if (columns.size() != arguments.size())
    {
        DBCLIENT_LOG_WARN("mismatch in columns and data, table: " << tableName);
        return false;
    }

    std::string insertStatement = generateInsertStatement(tableName, columns);

    sqlite3_stmt* statement = nullptr;
    if (!mDataPrivate->prepareStatement(insertStatement, &statement))
    {
        DBCLIENT_LOG_WARN("prepare statement failed, table: " << tableName);
        return false;
    }
    StatementPtr statementGuard(statement, &sqlite3_finalize);

    bool success = true;
    for (size_t i = 0; i < arguments.size(); ++i)
    {
        if (!mDataPrivate->bindDBType(statement, arguments[i], static_cast<int>(i + 1)))
        {
            DBCLIENT_LOG_WARN("bind statement failed, table: " << tableName);
            success = false;
            break;
        }
    }

    if (success)
    {
        if (auto result = sqlite3_step(statement); SQLITE_OK != result && SQLITE_DONE != result)
        {
            DBCLIENT_LOG_WARN("step statement failed, table: " << tableName << ", error code: " << result);
            success = false;
        }
    }

    if (auto result = sqlite3_finalize(statementGuard.release()); SQLITE_OK != result && SQLITE_DONE != result)
    {
        DBCLIENT_LOG_WARN("finalize statement failed, table: " << tableName << ", error code: " << result);
        return false;
    }

    return success;
}

bool SqliteDatabaseWrapper::insertBatch(const std::string& tableName, const Columns& columns, const ListOfArguments& arguments, const std::source_location location)
{
    std::lock_guard<std::recursive_mutex> lock(mOperationMutex);
    DBCLIENT_LOG_DEBUG("batch insert into table: " << tableName
              << ", rows: " << arguments.size()
              << ", from: " << location.file_name() << '(' << location.line() << ')');

    if (columns.empty() || arguments.empty())
    {
        DBCLIENT_LOG_WARN("insert empty data into table: " << tableName);
        return false;
    }

    for (const auto& argument : arguments)
    {
        if (columns.size() != argument.size())
        {
            DBCLIENT_LOG_ERROR("mismatch in columns and data, table: " << tableName);
            return false;
        }
    }

    size_t insertedCount = 0;
    const bool success = executeInSavepoint([&]() {
        std::string insertStatement = generateInsertStatement(tableName, columns);
        sqlite3_stmt* statement = nullptr;
        if (!mDataPrivate->prepareStatement(insertStatement, &statement))
        {
            DBCLIENT_LOG_ERROR("prepare statement failed for batch insert, table: " << tableName);
            return false;
        }
        StatementPtr statementGuard(statement, &sqlite3_finalize);

        bool rowsSucceeded = true;

        for (const auto& argument : arguments)
        {
            for (size_t i = 0; i < argument.size(); ++i)
            {
                if (!mDataPrivate->bindDBType(statement, argument[i], static_cast<int>(i + 1)))
                {
                    DBCLIENT_LOG_ERROR("bind failed at row " << insertedCount << ", table: " << tableName);
                    rowsSucceeded = false;
                    break;
                }
            }

            if (!rowsSucceeded) break;

            if (auto result = sqlite3_step(statement); SQLITE_OK != result && SQLITE_DONE != result)
            {
                DBCLIENT_LOG_ERROR("step failed at row " << insertedCount << ", table: " << tableName << ", error: " << result);
                rowsSucceeded = false;
                break;
            }

            if (auto result = sqlite3_reset(statement); SQLITE_OK != result)
            {
                DBCLIENT_LOG_ERROR("reset failed at row " << insertedCount << ", table: " << tableName << ", error: " << result);
                rowsSucceeded = false;
                break;
            }

            ++insertedCount;
        }

        if (sqlite3_finalize(statementGuard.release()) != SQLITE_OK)
        {
            rowsSucceeded = false;
        }

        return rowsSucceeded;
    });

    if (success)
    {
        DBCLIENT_LOG_INFO("batch insert completed, table: " << tableName
            << ", rows: " << insertedCount);
    }
    else
    {
        DBCLIENT_LOG_WARN("batch insert failed, table: " << tableName);
    }
    return success;
}

std::string SqliteDatabaseWrapper::generateInsertStatement(const std::string& tableName, const Columns& columns) const
{
    std::stringstream insertStatement;

    std::string fieldsStatement = std::string("(") + std::accumulate(std::next(columns.begin()), columns.end(), columns.front(), [](std::string a, std::string b){return a+","+b;}) + ")";

    std::vector<std::string> columnFileds;
    columnFileds.reserve(columns.size());
    int currentIndex = 1;
    std::transform(columns.cbegin(), columns.cend(), std::back_inserter(columnFileds), [&currentIndex](const std::string& ) {
        return "?" + std::to_string(currentIndex++);
    });

    std::string columnPlaceholderStatement= std::string("(") + std::accumulate(std::next(columnFileds.begin()), columnFileds.end(), columnFileds.front(), [](std::string a, std::string b){return a+","+b;}) + ")";

    insertStatement << "INSERT OR REPLACE INTO " << tableName << fieldsStatement << "VALUES" << columnPlaceholderStatement;
    return insertStatement.str();
}

std::string SqliteDatabaseWrapper::generateSelectStatement(const std::string& tableName, const Columns& columns, const ListsOfWhereCondition& arguments, size_t limit) const
{
    std::stringstream selectStatement;
    //select string
    if (columns.empty())
    {
        selectStatement << "SELECT * FROM " << tableName;
    }
    else
    {
        std::string columnsString = std::accumulate(std::next(columns.begin()), columns.end(), columns.front(),[](std::string a, std::string b){ return a + "," + b;});
        selectStatement << "SELECT " << columnsString << " FROM " << tableName;
    }
    //whre condition
    selectStatement << " " << createWhereCondition(arguments);
    if (limit > 0)
    {
        selectStatement << " LIMIT " << limit;
    }
    return selectStatement.str();
}

std::string SqliteDatabaseWrapper::createWhereCondition(const ListsOfWhereCondition& arguments) const
{
    if (arguments.empty())
    {
        return {};
    }

    std::stringstream whereStatement;
    std::map<std::string, std::vector<std::pair<WhereCondition, int>>> groupedWhereConditions;
    for (size_t i = 0; i < arguments.size(); ++i)
    {
        std::string name = std::get<0>(arguments[i]);
        if (auto it = groupedWhereConditions.find(name); it != groupedWhereConditions.end())
        {
            it->second.emplace_back( arguments[i], static_cast<int>(i + 1));
        }
        else
        {
            groupedWhereConditions[name] = { { arguments[i], static_cast<int>(i + 1) } };
        }
    }

    whereStatement << " WHERE ";
    // for (size_t groupIndex = 0; groupIndex < groupedWhereConditions.size(); ++groupIndex)
    size_t indexInGroup = 1;
    for (const auto& [name, group] : groupedWhereConditions)
    {
        whereStatement << " ( ";

        size_t currentIndex = 1;
        for (const auto& [condition, conditionIndex] : group)
        {
            const auto& tuple = condition;

            whereStatement << std::get<0>(tuple);

            if (std::get<2>(tuple) == DBOperatorType::Equal)
            {
                whereStatement << " = ?" << conditionIndex;
            }
            else if (std::get<2>(tuple) == DBOperatorType::Less)
            {
                whereStatement << " < ?" << conditionIndex;
            }
            else if (std::get<2>(tuple) == DBOperatorType::Greater)
            {
                whereStatement << " > ?" << conditionIndex;
            }
            else if (std::get<2>(tuple) == DBOperatorType::Match)
            {
                whereStatement << " MATCH ?" << conditionIndex;
            }
            else if (std::get<2>(tuple) == DBOperatorType::And)
            {
                whereStatement << " & ?" << conditionIndex;
            }
            else if (std::get<2>(tuple) == DBOperatorType::Like)
            {
                whereStatement << " LIKE ?" << conditionIndex;
            }
            else if (std::get<2>(tuple) == DBOperatorType::Not)
            {
                whereStatement << " <> ?" << conditionIndex;
            }
            else if ((std::get<2>(tuple) == DBOperatorType::In) || (std::get<2>(tuple) == DBOperatorType::NotIn))
            {
                if (std::get<2>(tuple) == DBOperatorType::NotIn)
                {
                    whereStatement << " NOT ";
                }
                whereStatement << " IN(" << conditionIndex << ")";
            }
            else
            {
                DBCLIENT_LOG_WARN("Invalid operator in fetchFromDatabase");
                return "";
            }

            if (currentIndex < group.size())
            {
                whereStatement << " OR ";
            }

            ++currentIndex;
        }

        whereStatement << " ) ";

        if (indexInGroup < groupedWhereConditions.size())
        {
            whereStatement << " AND ";
        }

        ++indexInGroup;
    }

    return whereStatement.str();
}

void SqliteDatabaseWrapper::fetchFromDatabase(const std::string& tableName, const Columns& columns, const ListsOfWhereCondition& arguments, DatabaseDataRecordsCallback func, size_t limit, const std::source_location location)
{
    if (!func) return;
    DatabaseDataRecords result;
    {
        std::lock_guard<std::recursive_mutex> lock(mOperationMutex);
        const auto read = [&]() -> bool {
            const auto sql = generateSelectStatement(tableName, columns, arguments, limit);
            sqlite3_stmt* rawStatement = nullptr;
            if (!mDataPrivate->prepareStatement(sql, &rawStatement)) return false;
            StatementPtr statement(rawStatement, &sqlite3_finalize);
            for (size_t i = 0; i < arguments.size(); ++i)
            {
                if (!mDataPrivate->bindDBType(statement.get(),
                    std::get<1>(arguments[i]), static_cast<int>(i + 1)))
                {
                    return false;
                }
            }
            mDataPrivate->extractResultsFromStatement(statement.get(), result);
            return sqlite3_finalize(statement.release()) == SQLITE_OK;
        };
        if (!read())
        {
            DBCLIENT_LOG_WARN("fetch failed, table: " << tableName
                << ", from: " << location.file_name() << '(' << location.line() << ')');
            result.clear();
        }
    }
    // Release this operation's lock before invoking the caller.
    func(result);
}

std::string SqliteDatabaseWrapper::generateUpdateStatement(const std::string& tableName, const Columns& columns, const ListsOfWhereCondition& conditions) const
{
    std::stringstream updateStatement;
    updateStatement << "UPDATE " << tableName << " SET ";

    for (size_t i = 0; i < columns.size(); ++i)
    {
        updateStatement << columns[i] << " = ?" << (i + 1);
        if (i + 1 < columns.size())
        {
            updateStatement << ", ";
        }
    }

    // WHERE conditions use indices after the SET columns
    if (!conditions.empty())
    {
        updateStatement << " WHERE ";
        for (size_t i = 0; i < conditions.size(); ++i)
        {
            const auto& [colName, value, op] = conditions[i];
            size_t paramIndex = columns.size() + i + 1;

            updateStatement << colName;
            switch (op)
            {
                case DBOperatorType::Equal:   updateStatement << " = ?" << paramIndex; break;
                case DBOperatorType::Less:    updateStatement << " < ?" << paramIndex; break;
                case DBOperatorType::Greater: updateStatement << " > ?" << paramIndex; break;
                case DBOperatorType::Not:     updateStatement << " <> ?" << paramIndex; break;
                case DBOperatorType::Like:    updateStatement << " LIKE ?" << paramIndex; break;
                case DBOperatorType::IsNull:  updateStatement << " IS NULL"; break;
                default:                      updateStatement << " = ?" << paramIndex; break;
            }

            if (i + 1 < conditions.size())
            {
                updateStatement << " AND ";
            }
        }
    }

    return updateStatement.str();
}

std::string SqliteDatabaseWrapper::generateDeleteStatement(const std::string& tableName, const ListsOfWhereCondition& conditions) const
{
    std::stringstream deleteStatement;
    deleteStatement << "DELETE FROM " << tableName;

    if (!conditions.empty())
    {
        deleteStatement << " WHERE ";
        for (size_t i = 0; i < conditions.size(); ++i)
        {
            const auto& [colName, value, op] = conditions[i];
            size_t paramIndex = i + 1;

            deleteStatement << colName;
            switch (op)
            {
                case DBOperatorType::Equal:   deleteStatement << " = ?" << paramIndex; break;
                case DBOperatorType::Less:    deleteStatement << " < ?" << paramIndex; break;
                case DBOperatorType::Greater: deleteStatement << " > ?" << paramIndex; break;
                case DBOperatorType::Not:     deleteStatement << " <> ?" << paramIndex; break;
                case DBOperatorType::Like:    deleteStatement << " LIKE ?" << paramIndex; break;
                case DBOperatorType::IsNull:  deleteStatement << " IS NULL"; break;
                default:                      deleteStatement << " = ?" << paramIndex; break;
            }

            if (i + 1 < conditions.size())
            {
                deleteStatement << " AND ";
            }
        }
    }

    return deleteStatement.str();
}

int64_t SqliteDatabaseWrapper::updateInDatabase(const std::string& tableName, const Columns& columns, const Arguments& values, const ListsOfWhereCondition& conditions, const std::source_location location)
{
    std::lock_guard<std::recursive_mutex> lock(mOperationMutex);
    DBCLIENT_LOG_DEBUG("update table: " << tableName << ", from: "
              << location.file_name() << '('
              << location.line() << ':'
              << location.column() << ") `"
              << location.function_name());

    if (columns.empty() || values.empty())
    {
        DBCLIENT_LOG_WARN("update with empty data, table: " << tableName);
        return -1;
    }

    if (columns.size() != values.size())
    {
        DBCLIENT_LOG_WARN("mismatch in columns and values, table: " << tableName);
        return -1;
    }

    std::string updateStatement = generateUpdateStatement(tableName, columns, conditions);

    sqlite3_stmt* statement = nullptr;
    if (!mDataPrivate->prepareStatement(updateStatement, &statement))
    {
        DBCLIENT_LOG_WARN("prepare statement failed, table: " << tableName);
        return -1;
    }
    StatementPtr statementGuard(statement, &sqlite3_finalize);

    // Bind SET values
    for (size_t i = 0; i < values.size(); ++i)
    {
        if (!mDataPrivate->bindDBType(statement, values[i], static_cast<int>(i + 1)))
        {
            DBCLIENT_LOG_WARN("bind SET value failed, table: " << tableName << ", index: " << i);
            sqlite3_finalize(statementGuard.release());
            return -1;
        }
    }

    // Bind WHERE values
    for (size_t i = 0; i < conditions.size(); ++i)
    {
        const auto& [colName, value, op] = conditions[i];
        if (op != DBOperatorType::IsNull)
        {
            if (!mDataPrivate->bindDBType(statement, value, static_cast<int>(values.size() + i + 1)))
            {
                DBCLIENT_LOG_WARN("bind WHERE value failed, table: " << tableName << ", index: " << i);
                sqlite3_finalize(statementGuard.release());
                return -1;
            }
        }
    }

    if (auto result = sqlite3_step(statement); SQLITE_OK != result && SQLITE_DONE != result)
    {
        DBCLIENT_LOG_WARN("step statement failed, table: " << tableName << ", error code: " << result);
        sqlite3_finalize(statementGuard.release());
        return -1;
    }

    int64_t changedRows = sqlite3_changes(sqlite3_db_handle(statement));

    if (auto result = sqlite3_finalize(statementGuard.release()); SQLITE_OK != result && SQLITE_DONE != result)
    {
        DBCLIENT_LOG_WARN("finalize statement failed, table: " << tableName << ", error code: " << result);
        return -1;
    }

    DBCLIENT_LOG_DEBUG("update completed, table: " << tableName << ", rows: " << changedRows);
    return changedRows;
}

bool SqliteDatabaseWrapper::updateBatch(const std::string& tableName, const Columns& keyColumns, const Columns& valueColumns, const ListOfArguments& items, const std::source_location location)
{
    std::lock_guard<std::recursive_mutex> lock(mOperationMutex);
    DBCLIENT_LOG_DEBUG("batch update table: " << tableName
              << ", rows: " << items.size()
              << ", from: " << location.file_name() << '(' << location.line() << ')');

    if (keyColumns.empty() || valueColumns.empty() || items.empty())
    {
        DBCLIENT_LOG_WARN("batch update with empty data, table: " << tableName);
        return false;
    }

    size_t expectedSize = keyColumns.size() + valueColumns.size();
    for (const auto& item : items)
    {
        if (item.size() != expectedSize)
        {
            DBCLIENT_LOG_ERROR("mismatch in item size, expected: " << expectedSize << ", got: " << item.size() << ", table: " << tableName);
            return false;
        }
    }

    size_t updatedCount = 0;
    const bool success = executeInSavepoint([&]() {
        // Build WHERE conditions from key columns
        ListsOfWhereCondition conditions;
        for (const auto& keyCol : keyColumns)
        {
            conditions.emplace_back(keyCol, DatabaseDataValue{}, DBOperatorType::Equal);
        }

        std::string updateStatement = generateUpdateStatement(tableName, valueColumns, conditions);

        sqlite3_stmt* statement = nullptr;
        if (!mDataPrivate->prepareStatement(updateStatement, &statement))
        {
            DBCLIENT_LOG_ERROR("prepare statement failed for batch update, table: " << tableName);
            return false;
        }
        StatementPtr statementGuard(statement, &sqlite3_finalize);

        bool rowsSucceeded = true;

        for (const auto& item : items)
        {
            // item layout: [keyValues..., valueValues...]
            // Bind order: SET values first (valueColumns), then WHERE values (keyColumns)

            // Bind SET values (from valueColumns portion of item)
            for (size_t i = 0; i < valueColumns.size(); ++i)
            {
                size_t itemIndex = keyColumns.size() + i;  // value columns come after key columns in item
                if (!mDataPrivate->bindDBType(statement, item[itemIndex], static_cast<int>(i + 1)))
                {
                    DBCLIENT_LOG_ERROR("bind SET value failed at row " << updatedCount << ", table: " << tableName);
                    rowsSucceeded = false;
                    break;
                }
            }

            if (!rowsSucceeded) break;

            // Bind WHERE values (from keyColumns portion of item)
            for (size_t i = 0; i < keyColumns.size(); ++i)
            {
                size_t paramIndex = valueColumns.size() + i + 1;
                if (!mDataPrivate->bindDBType(statement, item[i], static_cast<int>(paramIndex)))
                {
                    DBCLIENT_LOG_ERROR("bind WHERE value failed at row " << updatedCount << ", table: " << tableName);
                    rowsSucceeded = false;
                    break;
                }
            }

            if (!rowsSucceeded) break;

            if (auto result = sqlite3_step(statement); SQLITE_OK != result && SQLITE_DONE != result)
            {
                DBCLIENT_LOG_ERROR("step failed at row " << updatedCount << ", table: " << tableName << ", error: " << result);
                rowsSucceeded = false;
                break;
            }

            if (auto result = sqlite3_reset(statement); SQLITE_OK != result)
            {
                DBCLIENT_LOG_ERROR("reset failed at row " << updatedCount << ", table: " << tableName << ", error: " << result);
                rowsSucceeded = false;
                break;
            }

            ++updatedCount;
        }

        if (sqlite3_finalize(statementGuard.release()) != SQLITE_OK)
        {
            rowsSucceeded = false;
        }

        return rowsSucceeded;
    });

    if (success)
    {
        DBCLIENT_LOG_INFO("batch update completed, table: " << tableName
            << ", rows: " << updatedCount);
    }
    else
    {
        DBCLIENT_LOG_WARN("batch update failed, table: " << tableName);
    }
    return success;
}

int64_t SqliteDatabaseWrapper::deleteFromDatabase(const std::string& tableName, const ListsOfWhereCondition& conditions, const std::source_location location)
{
    std::lock_guard<std::recursive_mutex> lock(mOperationMutex);
    DBCLIENT_LOG_DEBUG("delete from table: " << tableName << ", from: "
              << location.file_name() << '('
              << location.line() << ':'
              << location.column() << ") `"
              << location.function_name());

    std::string deleteStatement = generateDeleteStatement(tableName, conditions);

    sqlite3_stmt* statement = nullptr;
    if (!mDataPrivate->prepareStatement(deleteStatement, &statement))
    {
        DBCLIENT_LOG_WARN("prepare statement failed, table: " << tableName);
        return -1;
    }
    StatementPtr statementGuard(statement, &sqlite3_finalize);

    // Bind WHERE values
    for (size_t i = 0; i < conditions.size(); ++i)
    {
        const auto& [colName, value, op] = conditions[i];
        if (op != DBOperatorType::IsNull)
        {
            if (!mDataPrivate->bindDBType(statement, value, static_cast<int>(i + 1)))
            {
                DBCLIENT_LOG_WARN("bind WHERE value failed, table: " << tableName << ", index: " << i);
                sqlite3_finalize(statementGuard.release());
                return -1;
            }
        }
    }

    if (auto result = sqlite3_step(statement); SQLITE_OK != result && SQLITE_DONE != result)
    {
        DBCLIENT_LOG_WARN("step statement failed, table: " << tableName << ", error code: " << result);
        sqlite3_finalize(statementGuard.release());
        return -1;
    }

    int64_t deletedRows = sqlite3_changes(sqlite3_db_handle(statement));

    if (auto result = sqlite3_finalize(statementGuard.release()); SQLITE_OK != result && SQLITE_DONE != result)
    {
        DBCLIENT_LOG_WARN("finalize statement failed, table: " << tableName << ", error code: " << result);
        return -1;
    }

    DBCLIENT_LOG_DEBUG("delete completed, table: " << tableName << ", rows: " << deletedRows);
    return deletedRows;
}

bool SqliteDatabaseWrapper::exists(const std::string& tableName, const ListsOfWhereCondition& conditions)
{
    std::lock_guard<std::recursive_mutex> lock(mOperationMutex);
    DBCLIENT_LOG_DEBUG("check exists in table: " << tableName);

    std::stringstream selectStatement;
    selectStatement << "SELECT 1 FROM " << tableName;

    if (!conditions.empty())
    {
        selectStatement << " WHERE ";
        for (size_t i = 0; i < conditions.size(); ++i)
        {
            const auto& [colName, value, op] = conditions[i];
            size_t paramIndex = i + 1;

            selectStatement << colName;
            switch (op)
            {
                case DBOperatorType::Equal:   selectStatement << " = ?" << paramIndex; break;
                case DBOperatorType::Less:    selectStatement << " < ?" << paramIndex; break;
                case DBOperatorType::Greater: selectStatement << " > ?" << paramIndex; break;
                case DBOperatorType::Not:     selectStatement << " <> ?" << paramIndex; break;
                case DBOperatorType::Like:    selectStatement << " LIKE ?" << paramIndex; break;
                case DBOperatorType::IsNull:  selectStatement << " IS NULL"; break;
                default:                      selectStatement << " = ?" << paramIndex; break;
            }

            if (i + 1 < conditions.size())
            {
                selectStatement << " AND ";
            }
        }
    }
    selectStatement << " LIMIT 1";

    sqlite3_stmt* statement = nullptr;
    if (!mDataPrivate->prepareStatement(selectStatement.str(), &statement))
    {
        DBCLIENT_LOG_WARN("prepare statement failed, table: " << tableName);
        return false;
    }
    StatementPtr statementGuard(statement, &sqlite3_finalize);

    // Bind WHERE values
    for (size_t i = 0; i < conditions.size(); ++i)
    {
        const auto& [colName, value, op] = conditions[i];
        if (op != DBOperatorType::IsNull)
        {
            if (!mDataPrivate->bindDBType(statement, value, static_cast<int>(i + 1)))
            {
                DBCLIENT_LOG_WARN("bind WHERE value failed, table: " << tableName << ", index: " << i);
                sqlite3_finalize(statementGuard.release());
                return false;
            }
        }
    }

    bool found = (sqlite3_step(statement) == SQLITE_ROW);
    sqlite3_finalize(statementGuard.release());

    DBCLIENT_LOG_DEBUG("exists check completed, table: " << tableName << ", found: " << found);
    return found;
}

int64_t SqliteDatabaseWrapper::count(const std::string& tableName, const ListsOfWhereCondition& conditions)
{
    std::lock_guard<std::recursive_mutex> lock(mOperationMutex);
    DBCLIENT_LOG_DEBUG("count in table: " << tableName);

    std::stringstream selectStatement;
    selectStatement << "SELECT COUNT(*) FROM " << tableName;

    if (!conditions.empty())
    {
        selectStatement << " WHERE ";
        for (size_t i = 0; i < conditions.size(); ++i)
        {
            const auto& [colName, value, op] = conditions[i];
            size_t paramIndex = i + 1;

            selectStatement << colName;
            switch (op)
            {
                case DBOperatorType::Equal:   selectStatement << " = ?" << paramIndex; break;
                case DBOperatorType::Less:    selectStatement << " < ?" << paramIndex; break;
                case DBOperatorType::Greater: selectStatement << " > ?" << paramIndex; break;
                case DBOperatorType::Not:     selectStatement << " <> ?" << paramIndex; break;
                case DBOperatorType::Like:    selectStatement << " LIKE ?" << paramIndex; break;
                case DBOperatorType::IsNull:  selectStatement << " IS NULL"; break;
                default:                      selectStatement << " = ?" << paramIndex; break;
            }

            if (i + 1 < conditions.size())
            {
                selectStatement << " AND ";
            }
        }
    }

    sqlite3_stmt* statement = nullptr;
    if (!mDataPrivate->prepareStatement(selectStatement.str(), &statement))
    {
        DBCLIENT_LOG_WARN("prepare statement failed, table: " << tableName);
        return -1;
    }
    StatementPtr statementGuard(statement, &sqlite3_finalize);

    // Bind WHERE values
    for (size_t i = 0; i < conditions.size(); ++i)
    {
        const auto& [colName, value, op] = conditions[i];
        if (op != DBOperatorType::IsNull)
        {
            if (!mDataPrivate->bindDBType(statement, value, static_cast<int>(i + 1)))
            {
                DBCLIENT_LOG_WARN("bind WHERE value failed, table: " << tableName << ", index: " << i);
                sqlite3_finalize(statementGuard.release());
                return -1;
            }
        }
    }

    int64_t rowCount = -1;
    if (sqlite3_step(statement) == SQLITE_ROW)
    {
        rowCount = sqlite3_column_int64(statement, 0);
    }

    sqlite3_finalize(statementGuard.release());

    DBCLIENT_LOG_DEBUG("count completed, table: " << tableName << ", count: " << rowCount);
    return rowCount;
}
/////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////
////////////////////Finish SqliteDatabaseWrapper Logic//////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////
}
