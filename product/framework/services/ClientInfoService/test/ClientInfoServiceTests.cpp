#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <random>
#include <string>
#include <typeindex>

#include <fakes/ucf/CoreFramework/FakeCoreFramework.h>
#include <fakes/ucf/services/FakeClientInfoService.h>
#include <ucf/services/ClientInfoService/ClientInfoServiceCreator.h>
#include <ucf/services/ClientInfoService/IClientInfoService.h>
#include <ucf/services/DataWarehouseSchema/DataWarehouseSchemas.h>
#include <ucf/services/DataWarehouseService/DatabaseConfig.h>
#include <ucf/services/DataWarehouseService/DatabaseDataRecord.h>
#include <ucf/services/DataWarehouseService/DataWarehouseServiceCreator.h>
#include <ucf/services/DataWarehouseService/IDataWarehouseService.h>
#include <ucf/utilities/FilePathUtils/FilePathUtils.h>

#include "AccountDBAccess.h"
#include "ClientInfoManager.h"

#if defined(_WIN32)
#include <catch2/generators/catch_generators.hpp>
#include <windows.h>
#endif

TEST_CASE("ClientInfoService can be created through its public creator", "[ClientInfoService]")
{
    auto fakeCoreFramework = std::make_shared<ucf::framework::fakes::FakeCoreFramework>();
    REQUIRE(fakeCoreFramework != nullptr);

    auto clientInfoService = ucf::service::impl::createClientInfoService(fakeCoreFramework);
    REQUIRE(clientInfoService != nullptr);
    REQUIRE(clientInfoService->getServiceName() == "ClientInfoService");
}

#if defined(_WIN32)

namespace {

class ScopedEnvironmentVariable
{
public:
    ScopedEnvironmentVariable(const wchar_t* name, const wchar_t* value)
        : mName(name)
    {
        const DWORD size = GetEnvironmentVariableW(mName, nullptr, 0);
        if (size != 0)
        {
            mPreviousValue.resize(size);
            REQUIRE(GetEnvironmentVariableW(mName, mPreviousValue.data(), size) < size);
        }
        REQUIRE(SetEnvironmentVariableW(mName, value) != 0);
    }

    ~ScopedEnvironmentVariable()
    {
        SetEnvironmentVariableW(mName, mPreviousValue.empty() ? nullptr : mPreviousValue.c_str());
    }

private:
    const wchar_t* mName;
    std::wstring mPreviousValue;
};

} // namespace

TEST_CASE("ClientInfoService returns UTF-8 cache paths for a Chinese Windows user directory", "[ClientInfoService]")
{
    auto fakeCoreFramework = std::make_shared<ucf::framework::fakes::FakeCoreFramework>();
    auto clientInfoService = ucf::service::impl::createClientInfoService(fakeCoreFramework);
    REQUIRE(clientInfoService);

    const auto userProfile = std::filesystem::path(L"C:\\Users\\\u4E2D\u6587\u7528\u6237");
    const auto localAppData = userProfile / L"AppData" / L"Local";
    const bool useLocalAppData = GENERATE(true, false);
    CAPTURE(useLocalAppData);
    const ScopedEnvironmentVariable profile(L"USERPROFILE", userProfile.c_str());
    const ScopedEnvironmentVariable local(L"LOCALAPPDATA", useLocalAppData ? localAppData.c_str() : L"");

    const auto cacheUtf8 = clientInfoService->getAppCacheStoragePath();
    const auto miniAppCacheUtf8 = clientInfoService->getMiniAppCacheStoragePath();
    const std::filesystem::path cache(std::u8string(cacheUtf8.begin(), cacheUtf8.end()));
    const std::filesystem::path miniAppCache(std::u8string(miniAppCacheUtf8.begin(), miniAppCacheUtf8.end()));
    CHECK(cache.parent_path().parent_path() == (useLocalAppData ? localAppData : userProfile));
    CHECK(cache.filename() == L"app_cache");
    CHECK(miniAppCache == cache / L"mini_app");
}

#endif


namespace {

struct TemporaryDataDirectory
{
    TemporaryDataDirectory()
        : path(std::filesystem::temp_directory_path() /
               ("templatetool-db-layout-" + std::to_string(std::random_device{}())))
    {
        REQUIRE(std::filesystem::create_directory(path));
    }

    ~TemporaryDataDirectory()
    {
        std::error_code error;
        std::filesystem::remove_all(path, error);
    }

    const std::filesystem::path path;
};

} // namespace

TEST_CASE("Client and account storage prepare separate databases", "[ClientInfoService][Storage]")
{
    using namespace ucf::service;
    using db::schema::SettingsTable;
    using db::schema::UserContactTable;

    const TemporaryDataDirectory temp;
    const auto dataRoot = temp.path / std::filesystem::path(u8"工作区");
    const auto warehouse = impl::createDataWarehouseService({});
    const auto oldPath = dataRoot / "shared_database.db";
    const model::SqliteDBConfig oldConfig("legacy", ucf::utilities::FilePathUtils::utf8FromPath(oldPath));
    REQUIRE(warehouse->initializeDB(oldConfig, {SettingsTable{}}) == InitializeDBResult::Created);
    REQUIRE(warehouse->insertIntoDatabase("legacy", SettingsTable::TableName,
        {SettingsTable::KeyField, SettingsTable::ValField}, {{"Language", 2}}));

    REQUIRE(ClientInfoManager::initializeSharedDatabase(*warehouse, dataRoot) == InitializeDBResult::Created);
    const auto fakeCoreFramework = std::make_shared<ucf::framework::fakes::FakeCoreFramework>();
    const auto clientInfo = std::make_shared<fakes::FakeClientInfoService>();
    ALLOW_CALL(*clientInfo, getAppDataStoragePath())
        .RETURN(ucf::utilities::FilePathUtils::utf8FromPath(dataRoot));
    ALLOW_CALL(*fakeCoreFramework, getServiceInternal(ANY(std::type_index)))
        .WITH(_1 == std::type_index(typeid(IDataWarehouseService)))
        .RETURN(std::static_pointer_cast<IService>(warehouse));
    ALLOW_CALL(*fakeCoreFramework, getServiceInternal(ANY(std::type_index)))
        .WITH(_1 == std::type_index(typeid(IClientInfoService)))
        .RETURN(std::static_pointer_cast<IService>(clientInfo));
    const AccountDBAccess accounts(fakeCoreFramework);
    const std::string userA = "00000000-0000-4000-8000-00000000000a";
    const std::string userB = "00000000-0000-4000-8000-00000000000b";
    const auto dbA = accounts.openUserDatabase(userA);
    const auto dbB = accounts.openUserDatabase(userB);

    REQUIRE(dbA);
    REQUIRE(dbB);
    CHECK(*dbA == "user:" + userA);
    CHECK(*dbB == "user:" + userB);
    CHECK_FALSE(accounts.openUserDatabase("../invalid"));
    CHECK_FALSE(accounts.openUserDatabase("00000000-0000-4000-8000-00000000000A"));
    CHECK(std::filesystem::is_regular_file(dataRoot / "shared" / "shared_database.db"));
    CHECK(std::filesystem::is_regular_file(dataRoot / "users" / userA / "user.db"));
    CHECK(std::filesystem::is_regular_file(dataRoot / "users" / userB / "user.db"));

    CHECK(warehouse->count("shared", SettingsTable::TableName, {}) == 0);
    CHECK(warehouse->count("shared", UserContactTable::TableName, {}) == -1);
    CHECK(warehouse->count("legacy", SettingsTable::TableName, {}) == 1);
    CHECK(warehouse->count(*dbA, SettingsTable::TableName, {}) == -1);
    CHECK(warehouse->count(*dbB, UserContactTable::TableName, {}) == 0);

    const auto write = [&](const std::string& dbId, const char* name) {
        return warehouse->insertIntoDatabase(dbId, UserContactTable::TableName,
            {UserContactTable::ContactIdField, UserContactTable::ContactFullNameField},
            {{"contact-42", name}});
    };
    const auto read = [&](const std::string& dbId) {
        std::string name;
        warehouse->fetchFromDatabase(dbId, UserContactTable::TableName,
            {UserContactTable::ContactFullNameField}, {}, [&](const auto& rows) {
                REQUIRE(rows.size() == 1);
                name = rows.front().getColumnData(UserContactTable::ContactFullNameField).getStringValue();
            });
        return name;
    };

    REQUIRE(write(*dbA, "Contact A"));
    REQUIRE(write(*dbB, "Contact B"));
    CHECK(read(*dbA) == "Contact A");
    CHECK(read(*dbB) == "Contact B");
    REQUIRE(accounts.closeUserDatabase(userA) == DbCloseResult::Closed);
    CHECK(warehouse->isDatabaseReady("shared"));
    CHECK(read(*dbB) == "Contact B");
    REQUIRE(accounts.openUserDatabase(userA) == dbA);
    CHECK(read(*dbA) == "Contact A");
}
