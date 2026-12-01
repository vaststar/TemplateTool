#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <memory>

#include <fakes/ucf/CoreFramework/FakeCoreFramework.h>
#include <fakes/ucf/services/FakeClientInfoService.h>
#include <ucf/services/AccountService/AccountServiceCreator.h>
#include <ucf/services/AccountService/IAccountService.h>
#include <ucf/services/DataWarehouseSchema/DataWarehouseSchemas.h>
#include <ucf/services/DataWarehouseService/DataWarehouseServiceCreator.h>
#include <ucf/services/DataWarehouseService/DatabaseConfig.h>
#include <ucf/services/DataWarehouseService/DatabaseDataValue.h>
#include <ucf/services/DataWarehouseService/IDataWarehouseService.h>
#include <ucf/utilities/FilePathUtils/FilePathUtils.h>
#include <ucf/utilities/UUIDUtils/UUIDUtils.h>

namespace {

namespace fs = std::filesystem;
using namespace ucf::service;
using ucf::utilities::FilePathUtils;
using ucf::utilities::UUIDUtils;

struct TempDirectory
{
    const fs::path path = fs::temp_directory_path() / ("templatetool-account-" + UUIDUtils::generateUUID());

    TempDirectory() { REQUIRE(fs::create_directory(path)); }

    ~TempDirectory()
    {
        std::error_code error;
        fs::remove_all(path, error);
    }
};

struct AccountFixture
{
    TempDirectory temp;
    const model::SqliteDBConfig sharedConfig{"shared", FilePathUtils::utf8FromPath(temp.path / "shared.sqlite")};
    const std::shared_ptr<ucf::framework::fakes::FakeCoreFramework> framework =
        std::make_shared<ucf::framework::fakes::FakeCoreFramework>();
    const std::shared_ptr<fakes::FakeClientInfoService> clientInfo = std::make_shared<fakes::FakeClientInfoService>();
    const std::shared_ptr<IDataWarehouseService> warehouse = impl::createDataWarehouseService(framework);
    const std::shared_ptr<IAccountService> accounts = impl::createAccountService(framework);
    std::unique_ptr<trompeloeil::expectation> clientInfoServiceCall;
    std::unique_ptr<trompeloeil::expectation> warehouseServiceCall;
    std::unique_ptr<trompeloeil::expectation> sharedConfigCall;
    std::unique_ptr<trompeloeil::expectation> appDataPathCall;

    AccountFixture()
    {
        const auto clientInfoService = std::static_pointer_cast<IService>(clientInfo);
        const auto warehouseService = std::static_pointer_cast<IService>(warehouse);
        const auto registryConfig = sharedConfig;
        const auto appDataPath = FilePathUtils::utf8FromPath(temp.path);
        clientInfoServiceCall = NAMED_ALLOW_CALL(*framework, getServiceInternal(std::type_index(typeid(IClientInfoService))))
            .RETURN(clientInfoService);
        warehouseServiceCall = NAMED_ALLOW_CALL(*framework, getServiceInternal(std::type_index(typeid(IDataWarehouseService))))
            .RETURN(warehouseService);
        sharedConfigCall = NAMED_ALLOW_CALL(*clientInfo, getSharedDBConfig()).RETURN(registryConfig);
        appDataPathCall = NAMED_ALLOW_CALL(*clientInfo, getAppDataStoragePath()).RETURN(appDataPath);
    }
};

} // namespace

TEST_CASE_METHOD(AccountFixture, "AccountService creates and renames local accounts with independent User DBs", "[AccountService]")
{
    REQUIRE(warehouse->initializeDB(sharedConfig, {db::schema::LocalAccountTable{}}) == InitializeDBResult::Created);
    const auto empty = accounts->listAccounts();
    REQUIRE(empty.has_value());
    CHECK(empty->empty());

    REQUIRE_FALSE(accounts->createAccount(" \t ").has_value());
    const auto first = accounts->createAccount("  Ada  ");
    const auto second = accounts->createAccount("Ada");
    REQUIRE(first.has_value());
    REQUIRE(second.has_value());
    CHECK(first->displayName == "Ada");
    CHECK(second->displayName == "Ada");
    REQUIRE(first->accountId != second->accountId);

    constexpr const char* userTableNames[] = {
        db::schema::UserContactTable::TableName,
        db::schema::PersonContactTable::TableName,
        db::schema::GroupContactTable::TableName,
        db::schema::DepartmentGroupTable::TableName,
        db::schema::TeamGroupTable::TableName,
        db::schema::FolderGroupTable::TableName,
        db::schema::ContactRelationTable::TableName,
        db::schema::ChatGroupTable::TableName,
        db::schema::ChatConversationTable::TableName,
        db::schema::ChatDirectoryRelationTable::TableName,
        db::schema::ChatMessageTable::TableName,
    };
    for (const auto& account : {*first, *second})
    {
        const auto userPath = temp.path / "profiles" / account.accountId / "user.sqlite";
        const auto userDbId = "user:" + account.accountId;
        REQUIRE(fs::is_regular_file(userPath));
        REQUIRE_FALSE(warehouse->isDatabaseReady(userDbId));
        const model::SqliteDBConfig userConfig{userDbId, FilePathUtils::utf8FromPath(userPath)};
        REQUIRE(warehouse->initializeDB(userConfig, {}) == InitializeDBResult::Created);
        for (const auto* tableName : userTableNames)
        {
            CAPTURE(tableName);
            CHECK(warehouse->count(userDbId, tableName, {}) == 0);
        }
    }

    REQUIRE_FALSE(accounts->renameAccount("unknown", "Grace"));
    REQUIRE_FALSE(accounts->renameAccount(first->accountId, " "));
    REQUIRE(accounts->renameAccount(first->accountId, "  Grace  "));

    const auto freshService = impl::createAccountService(framework);
    const auto saved = freshService->listAccounts();
    REQUIRE(saved.has_value());
    REQUIRE(saved->size() == 2);
    const auto renamed = std::ranges::find(*saved, first->accountId, &model::Account::accountId);
    REQUIRE(renamed != saved->end());
    CHECK(renamed->displayName == "Grace");
    const auto unchanged = std::ranges::find(*saved, second->accountId, &model::Account::accountId);
    REQUIRE(unchanged != saved->end());
    CHECK(unchanged->displayName == "Ada");
}

TEST_CASE_METHOD(AccountFixture, "AccountService only indexes accounts after a successful User DB setup", "[AccountService]")
{
    REQUIRE_FALSE(accounts->listAccounts().has_value());
    REQUIRE_FALSE(accounts->createAccount("Ada").has_value());
    REQUIRE_FALSE(fs::exists(temp.path / "profiles"));
    REQUIRE(warehouse->initializeDB(sharedConfig, {db::schema::LocalAccountTable{}}) == InitializeDBResult::Created);

    const auto profilesPath = temp.path / "profiles";
    {
        std::ofstream blocker(profilesPath);
        REQUIRE(blocker.good());
        blocker << "existing file";
    }
    REQUIRE_FALSE(accounts->createAccount("Ada").has_value());
    const auto saved = accounts->listAccounts();
    REQUIRE(saved.has_value());
    CHECK(saved->empty());
    CHECK(fs::is_regular_file(profilesPath));
}

TEST_CASE_METHOD(AccountFixture, "AccountService cleans up the staged User DB when indexing fails", "[AccountService]")
{
    using Table = db::schema::LocalAccountTable;
    const model::DBTableModel rejectingRegistry(Table::TableName, {
        {Table::IdField, "TEXT UNIQUE NOT NULL"},
        {Table::DisplayNameField, "TEXT NOT NULL CHECK (DISPLAY_NAME <> 'Rejected')"},
    });
    REQUIRE(warehouse->initializeDB(sharedConfig, {rejectingRegistry}) == InitializeDBResult::Created);
    const auto existing = accounts->createAccount("Ada");
    REQUIRE(existing.has_value());

    REQUIRE_FALSE(accounts->createAccount("Rejected").has_value());

    const auto saved = accounts->listAccounts();
    REQUIRE(saved.has_value());
    REQUIRE(saved->size() == 1);
    CHECK(saved->front().accountId == existing->accountId);
    const auto profilesPath = temp.path / "profiles";
    const auto existingDirectory = profilesPath / existing->accountId;
    REQUIRE(fs::is_regular_file(existingDirectory / "user.sqlite"));
    for (const auto& entry : fs::directory_iterator(profilesPath))
    {
        CHECK(entry.path() == existingDirectory);
    }
}
