#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include <fakes/ucf/CoreFramework/FakeCoreFramework.h>
#include <ucf/CoreFramework/CoreFrameworkCreator.h>
#include <ucf/CoreFramework/ICoreFramework.h>
#include <ucf/services/ClientInfoService/ClientInfoServiceCreator.h>
#include <ucf/services/ClientInfoService/IClientInfoService.h>
#include <ucf/services/DataWarehouseSchema/DataWarehouseSchemas.h>
#include <ucf/services/DataWarehouseService/DatabaseConfig.h>
#include <ucf/services/DataWarehouseService/DatabaseDataRecord.h>
#include <ucf/services/DataWarehouseService/DataWarehouseServiceCreator.h>
#include <ucf/services/DataWarehouseService/IDataWarehouseService.h>
#include <ucf/utilities/FilePathUtils/FilePathUtils.h>

#include "AccountDBAccess.h"
#include "AccountTestStorage.h"

#if defined(_WIN32)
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
    const std::filesystem::path cache(std::u8string(cacheUtf8.begin(), cacheUtf8.end()));
    CHECK(cache.parent_path().parent_path() == (useLocalAppData ? localAppData : userProfile));
    CHECK(cache.filename() == L"app_cache");
}

#endif


namespace {

using namespace ucf::service;
using test::ScopedStorageRoot;
using test::TemporaryDirectory;

constexpr auto kStoredLanguage = model::LanguageType::FRENCH;
constexpr auto kStoredTheme = model::ThemeType::Dark;

struct ClientRuntime
{
    const std::shared_ptr<ucf::framework::ICoreFramework> core = ucf::framework::createCoreFramework();
    const std::shared_ptr<IDataWarehouseService> warehouse = impl::createDataWarehouseService(core);
    const std::shared_ptr<IClientInfoService> client = impl::createClientInfoService(core);

    ClientRuntime()
    {
        core->initCoreFramework();
        core->registerService<IDataWarehouseService>(warehouse);
        core->registerService<IClientInfoService>(client);
    }

    ~ClientRuntime() { core->exitCoreFramework(); }

    std::filesystem::path dataRoot() const
    {
        return ucf::utilities::FilePathUtils::pathFromUtf8(client->getAppDataStoragePath());
    }
};

class ClientInfoObserver final : public IClientInfoServiceCallback
{
public:
    enum class Event { SharedDatabaseReady, ClientInfoReady };

    explicit ClientInfoObserver(const ClientRuntime& runtime)
        : mRuntime(runtime)
        , mInitialLanguage(runtime.client->getApplicationLanguage())
        , mInitialTheme(runtime.client->getCurrentThemeType())
    {
    }

    void onSharedDatabaseReady(const std::string& dbId) override
    {
        events.push_back(Event::SharedDatabaseReady);
        CHECK(dbId == "shared");
        CHECK(mRuntime.warehouse->isDatabaseReady(dbId));
        CHECK_FALSE(mRuntime.client->isClientInfoReady());
        CHECK(mRuntime.client->getApplicationLanguage() == mInitialLanguage);
        CHECK(mRuntime.client->getCurrentThemeType() == mInitialTheme);
    }

    void onClientInfoReady() override
    {
        events.push_back(Event::ClientInfoReady);
        CHECK(mRuntime.client->isClientInfoReady());
        language = mRuntime.client->getApplicationLanguage();
        theme = mRuntime.client->getCurrentThemeType();
    }

    void onClientInfoLoadFailed(ClientInfoLoadError error) override { failures.push_back(error); }
    void onClientThemeChanged(model::ThemeType) override {}

    std::vector<Event> events;
    std::vector<ClientInfoLoadError> failures;
    model::LanguageType language = model::LanguageType::CHINESE_SIMPLIFIED;
    model::ThemeType theme = model::ThemeType::SystemDefault;

private:
    const ClientRuntime& mRuntime;
    const model::LanguageType mInitialLanguage;
    const model::ThemeType mInitialTheme;
};

} // namespace

TEST_CASE("ClientInfoService loads the shared SQLite database once", "[ClientInfoService][Startup]")
{
    using Event = ClientInfoObserver::Event;
    using db::schema::SettingsTable;

    const bool alreadyOpen = GENERATE(false, true);
    CAPTURE(alreadyOpen);
    const TemporaryDirectory temp;
    const ScopedStorageRoot storage(temp.path);
    const ClientRuntime runtime;
    const auto path = runtime.dataRoot() / "shared" / "shared_database.db";
    const std::string seedId = alreadyOpen ? "shared" : "seed";
    const model::SqliteDBConfig seed(seedId, ucf::utilities::FilePathUtils::utf8FromPath(path));
    REQUIRE(runtime.warehouse->initializeDB(seed, db::schema::sharedDatabaseTables()) == InitializeDBResult::Created);
    REQUIRE(runtime.warehouse->insertIntoDatabase(seedId, SettingsTable::TableName,
        {SettingsTable::KeyField, SettingsTable::ValField},
        {{"Language", static_cast<int>(kStoredLanguage)}, {"Theme", static_cast<int>(kStoredTheme)}}));
    if (!alreadyOpen)
    {
        REQUIRE(runtime.warehouse->closeDB(seedId) == DbCloseResult::Closed);
    }

    runtime.core->initServices();
    const auto observer = std::make_shared<ClientInfoObserver>(runtime);
    runtime.client->registerCallback(observer);
    CHECK_FALSE(runtime.client->isClientInfoReady());
    CHECK(runtime.client->getSharedDatabaseId().has_value() == alreadyOpen);

    runtime.client->initializeAppClient();
    runtime.client->initializeAppClient();

    const auto dbId = runtime.client->getSharedDatabaseId();
    REQUIRE(dbId);
    CHECK(runtime.warehouse->isDatabaseReady(*dbId));

    const std::vector expected{Event::SharedDatabaseReady, Event::ClientInfoReady};
    CHECK(observer->events == expected);
    CHECK(observer->failures.empty());
    CHECK(observer->language == kStoredLanguage);
    CHECK(observer->theme == kStoredTheme);
    CHECK(runtime.warehouse->isDatabaseReady("shared"));
    CHECK_FALSE(runtime.warehouse->isDatabaseReady("test"));
    CHECK_FALSE(std::filesystem::exists(runtime.dataRoot() / "shared_database.db"));
}

TEST_CASE("ClientInfoService can retry opening the shared database after a failure", "[ClientInfoService][Startup]")
{
    using Event = ClientInfoObserver::Event;

    const TemporaryDirectory temp;
    const ScopedStorageRoot storage(temp.path);
    const ClientRuntime runtime;
    runtime.core->initServices();
    const auto observer = std::make_shared<ClientInfoObserver>(runtime);
    runtime.client->registerCallback(observer);

    const auto path = runtime.dataRoot() / "shared" / "shared_database.db";
    REQUIRE(std::filesystem::create_directories(path));
    runtime.client->initializeAppClient();
    CHECK_FALSE(runtime.client->isClientInfoReady());
    CHECK_FALSE(runtime.warehouse->isDatabaseReady("shared"));
    CHECK(observer->events.empty());
    const std::vector expectedFailures{ClientInfoLoadError::DbInitializationFailed};
    CHECK(observer->failures == expectedFailures);

    REQUIRE(std::filesystem::remove(path));
    runtime.client->initializeAppClient();
    const std::vector expected{Event::SharedDatabaseReady, Event::ClientInfoReady};
    CHECK(observer->events == expected);
    CHECK(observer->failures == expectedFailures);
}

TEST_CASE("Client and account storage prepare separate databases", "[ClientInfoService][Storage]")
{
    using namespace ucf::service;
    using db::schema::SettingsTable;
    using db::schema::UserContactTable;

    const TemporaryDirectory temp;
#if defined(_WIN32)
    const ScopedStorageRoot storage(temp.path);
#else
    const ScopedStorageRoot storage(temp.path / std::filesystem::path(u8"工作区"));
#endif
    const ClientRuntime runtime;
    runtime.core->initServices();
    const auto dataRoot = runtime.dataRoot();
    const auto& warehouse = runtime.warehouse;
    runtime.client->initializeAppClient();
    REQUIRE(runtime.client->isClientInfoReady());
    const auto sharedId = runtime.client->getSharedDatabaseId();
    REQUIRE(sharedId);
    CHECK_FALSE(warehouse->isDatabaseReady("test"));
    const AccountDBAccess accounts(runtime.core);
    const std::string userA = "00000000-0000-4000-8000-00000000000a";
    const std::string userB = "00000000-0000-4000-8000-00000000000b";
    const auto dbA = accounts.openAccountDatabase(userA, true);
    const auto dbB = accounts.openAccountDatabase(userB, true);

    REQUIRE(dbA);
    REQUIRE(dbB);
    CHECK(*dbA == "data:" + userA);
    CHECK(*dbB == "data:" + userB);
    CHECK_FALSE(accounts.openAccountDatabase("../invalid", true));
    CHECK_FALSE(accounts.openAccountDatabase("00000000-0000-4000-8000-00000000000A", true));
    CHECK(std::filesystem::is_regular_file(dataRoot / "shared" / "shared_database.db"));
    CHECK(std::filesystem::is_regular_file(dataRoot / "users" / userA / "data.db"));
    CHECK(std::filesystem::is_regular_file(dataRoot / "users" / userB / "data.db"));

    CHECK(warehouse->count(*sharedId, SettingsTable::TableName, {}) == 0);
    CHECK(warehouse->count(*sharedId, UserContactTable::TableName, {}) == -1);
    CHECK(warehouse->count(*sharedId, db::schema::AccountStartupTable::TableName, {}) == 0);
    CHECK(warehouse->count(*sharedId, db::schema::AccountTable::TableName, {}) == -1);
    CHECK(warehouse->count(*dbA, db::schema::AccountTable::TableName, {}) == 0);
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
    REQUIRE(accounts.closeAccountDatabase(*dbA) == DbCloseResult::Closed);
    CHECK(warehouse->isDatabaseReady(*sharedId));
    CHECK(read(*dbB) == "Contact B");
    REQUIRE(accounts.openAccountDatabase(userA, false) == dbA);
    CHECK(read(*dbA) == "Contact A");
}
