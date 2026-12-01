#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <random>

#include <fakes/ucf/CoreFramework/FakeCoreFramework.h>
#include <ucf/services/DataWarehouseService/DatabaseConfig.h>
#include <ucf/services/DataWarehouseService/DatabaseDataRecord.h>
#include <ucf/services/DataWarehouseService/DatabaseTableModel.h>
#include <ucf/services/DataWarehouseService/DataWarehouseServiceCreator.h>
#include <ucf/services/DataWarehouseService/IDataWarehouseService.h>

TEST_CASE("DataWarehouseService can be created through its public creator", "[DataWarehouseService]")
{
    auto fakeCoreFramework = std::make_shared<ucf::framework::fakes::FakeCoreFramework>();
    REQUIRE(fakeCoreFramework != nullptr);

    auto service = ucf::service::impl::createDataWarehouseService(fakeCoreFramework);
    REQUIRE(service != nullptr);
    REQUIRE(service->getServiceName() == "DataWarehouseService");
}

TEST_CASE("DataWarehouseService rejects unsupported database configuration", "[DataWarehouseService]")
{
    auto fakeCoreFramework = std::make_shared<ucf::framework::fakes::FakeCoreFramework>();
    auto service = ucf::service::impl::createDataWarehouseService(fakeCoreFramework);
    const ucf::service::model::DBConfig unsupportedConfig("unsupported");

    REQUIRE(
        service->initializeDB(unsupportedConfig, {}) ==
        ucf::service::InitializeDBResult::Failed);
}

namespace {

struct TemporaryDirectory
{
    TemporaryDirectory()
        : path(std::filesystem::temp_directory_path() /
               ("template-tool-warehouse-" + std::to_string(std::random_device{}())))
    {
        REQUIRE(std::filesystem::create_directory(path));
    }

    ~TemporaryDirectory()
    {
        std::error_code error;
        std::filesystem::remove_all(path, error);
    }

    const std::filesystem::path path;
};

} // namespace

TEST_CASE("DataWarehouseService opens and closes disk databases independently", "[DataWarehouseService]")
{
    using ucf::service::DbCloseResult;
    using ucf::service::InitializeDBResult;
    using ucf::service::model::DBTableModel;
    using ucf::service::model::SqliteDBConfig;

    const TemporaryDirectory temp;
    const auto pathA = temp.path / "a.db";
    const auto pathB = temp.path / "b.db";
    const auto config = [](const std::string& id, const std::filesystem::path& path) {
        const auto utf8 = path.u8string();
        return SqliteDBConfig(id, std::string(utf8.begin(), utf8.end()));
    };
    const auto databaseA = config("a", pathA);
    const auto databaseB = config("b", pathB);
    const std::vector<DBTableModel> tables{
        DBTableModel("Records", {{"Id", "INTEGER PRIMARY KEY"}, {"Value", "TEXT NOT NULL"}})
    };
    const auto service = ucf::service::impl::createDataWarehouseService({});

    REQUIRE(service->initializeDB(databaseA, tables) == InitializeDBResult::Created);
    REQUIRE(service->initializeDB(databaseB, tables) == InitializeDBResult::Created);
    CHECK(std::filesystem::is_regular_file(pathA));
    CHECK(std::filesystem::is_regular_file(pathB));

    const auto write = [&](const std::string& id, const std::string& value) {
        return service->insertIntoDatabase(id, "Records", {"Id", "Value"}, {{1, value}});
    };
    const auto read = [&](const std::string& id) {
        std::string value;
        service->fetchFromDatabase(id, "Records", {"Value"}, {}, [&](const auto& rows) {
            REQUIRE(rows.size() == 1);
            value = rows.front().getColumnData("Value").getStringValue();
            CHECK(service->closeDB(id) == DbCloseResult::Busy);
        });
        return value;
    };

    REQUIRE(write("a", "A"));
    REQUIRE(write("b", "B"));
    CHECK(read("a") == "A");
    CHECK(read("b") == "B");

    REQUIRE(service->closeDB("a") == DbCloseResult::Closed);
    CHECK(service->closeDB("a") == DbCloseResult::AlreadyClosed);
    CHECK_FALSE(service->isDatabaseReady("a"));
    CHECK(service->isDatabaseReady("b"));
    CHECK_FALSE(write("a", "closed"));
    REQUIRE(write("b", "B updated"));

    REQUIRE(service->initializeDB(databaseA, tables) == InitializeDBResult::Created);
    CHECK(read("a") == "A");
    CHECK(read("b") == "B updated");

    REQUIRE(service->closeDB("b") == DbCloseResult::Closed);
    CHECK_FALSE(service->isDatabaseReady("b"));
    CHECK(read("a") == "A");
    REQUIRE(service->initializeDB(databaseB, tables) == InitializeDBResult::Created);
    CHECK(read("b") == "B updated");
}
