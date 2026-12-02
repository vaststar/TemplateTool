#include "ClientInfoManager.h"

#include <filesystem>
#include <utility>

#include <appVersion.h>
#include <ucf/CoreFramework/ICoreFramework.h>

#include <ucf/services/DataWarehouseSchema/DataWarehouseSchemas.h>
#include <ucf/services/DataWarehouseService/DatabaseConfig.h>
#include <ucf/services/DataWarehouseService/IDataWarehouseService.h>

#include <ucf/utilities/FilePathUtils/FilePathUtils.h>
#include <ucf/utilities/SystemUtils/SystemUtils.h>
#include <ucf/utilities/UUIDUtils/UUIDUtils.h>

#include "ClientInfoModel.h"
#include "ClientInfoServiceLogger.h"

#ifdef _WIN32
#include <windows.h>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#else
#include <unistd.h>
#endif

namespace ucf::service{
static constexpr const char* APP_DATA_FOLDER_NAME = "app_data";
static constexpr const char* APP_LOG_FOLDER_NAME = "app_log";
static constexpr const char* APP_CRASH_FOLDER_NAME = "app_crash";
static constexpr const char* APP_HANG_FOLDER_NAME = "app_hang";
static constexpr const char* APP_CACHE_FOLDER_NAME = "app_cache";
static constexpr const char* MINI_APP_ROOT_FOLDER_NAME = "mini_app";
static constexpr const char* MINI_APP_PACKAGES_FOLDER_NAME = "packages";
static constexpr const char* MINI_APP_STORAGE_FOLDER_NAME = "storage";

ClientInfoManager::ClientInfoManager(ucf::framework::ICoreFrameworkWPtr coreFramework)
    : mCoreFrameworkWPtr(coreFramework)
    , mClientInfoModel(std::make_unique<ClientInfoModel>(coreFramework))
{
    SERVICE_LOG_DEBUG("ClientInfoManager constructed, address: " << this);
    if (!ucf::utilities::FilePathUtils::EnsureDirectoryExists(getDataStoragePath()))
    {
        SERVICE_LOG_ERROR(
            "Data storage directory creation failed, path: "
            << getDataStoragePath());
    }
    if (!ucf::utilities::FilePathUtils::EnsureDirectoryExists(getLogStoragePath()))
    {
        SERVICE_LOG_ERROR(
            "Log storage directory creation failed, path: "
            << getLogStoragePath());
    }
}

ClientInfoManager::~ClientInfoManager()
{
    SERVICE_LOG_DEBUG("ClientInfoManager destroying, address: " << this);
}

// ===== Static metadata =====

model::Version ClientInfoManager::getApplicationVersion() const
{
    return model::Version{AppVersion::VERSION_MAJOR, AppVersion::VERSION_MINOR, AppVersion::VERSION_PATCH, AppVersion::VERSION_BUILD};
}

model::ProductInfo ClientInfoManager::getProductInfo() const
{
    return model::ProductInfo{
        AppInfo::COMPANY_NAME,
        AppInfo::COPYRIGHT,
        AppInfo::PRODUCT_NAME,
        AppInfo::PRODUCT_DESCRIPTION
    };
}

// ===== Settings (delegated) =====

model::LanguageType ClientInfoManager::getApplicationLanguage() const
{
    return mClientInfoModel->getLanguage();
}

void ClientInfoManager::setApplicationLanguage(model::LanguageType languageType)
{
    mClientInfoModel->setLanguage(languageType);
}

std::vector<model::LanguageType> ClientInfoManager::getSupportedLanguages() const
{
    return {model::LanguageType::ENGLISH, model::LanguageType::CHINESE_SIMPLIFIED, model::LanguageType::CHINESE_TRADITIONAL, model::LanguageType::FRENCH, model::LanguageType::GERMAN,
            model::LanguageType::ITALIAN, model::LanguageType::SPANISH, model::LanguageType::PORTUGUESE, model::LanguageType::JAPANESE, model::LanguageType::KOREAN, model::LanguageType::RUSSIAN};
}

void ClientInfoManager::setCurrentThemeType(model::ThemeType themeType)
{
    mClientInfoModel->setTheme(themeType);
}

model::ThemeType ClientInfoManager::getCurrentThemeType() const
{
    return mClientInfoModel->getTheme();
}

std::vector<model::ThemeType> ClientInfoManager::getSupportedThemeTypes() const
{
    return {model::ThemeType::SystemDefault, model::ThemeType::Dark, model::ThemeType::Light};
}

// ===== Shared DB lifecycle =====

InitializeDBResult ClientInfoManager::initializeSharedDatabase(
    IDataWarehouseService& warehouse, const std::filesystem::path& appDataRoot)
{
    const auto filePath = appDataRoot / "shared" / "shared_database.db";
    const model::SqliteDBConfig config{kSharedDatabaseId, ucf::utilities::FilePathUtils::utf8FromPath(filePath)};
    return warehouse.initializeDB(config, db::schema::sharedDatabaseTables());
}

InitializeDBResult ClientInfoManager::initializeSharedDatabase() const
{
    const auto coreFramework = mCoreFrameworkWPtr.lock();
    const auto warehouse = coreFramework ? coreFramework->getService<IDataWarehouseService>().lock() : nullptr;
    return warehouse ? initializeSharedDatabase(*warehouse, getNativeDataStoragePath()) : InitializeDBResult::Failed;
}

model::SqliteDBConfig ClientInfoManager::getSharedDBConfig() const
{
    return model::SqliteDBConfig("test", ucf::utilities::FilePathUtils::joinPaths(std::filesystem::path(getDataStoragePath()), "shared_database.db").string(), "");
}

void ClientInfoManager::initializeAppClient()
{
    auto coreFramework = mCoreFrameworkWPtr.lock();
    if (!coreFramework)
    {
        mClientInfoModel->reportInitializationFailure(ClientInfoLoadError::DbServiceUnavailable);
        return;
    }
    auto dataWarehouseService = coreFramework->getService<ucf::service::IDataWarehouseService>().lock();
    if (!dataWarehouseService)
    {
        SERVICE_LOG_ERROR("initializeAppClient: DataWarehouseService unavailable");
        mClientInfoModel->reportInitializationFailure(ClientInfoLoadError::DbServiceUnavailable);
        return;
    }

    auto dbConfig = getSharedDBConfig();
    SERVICE_LOG_DEBUG(
        "Application client initialization requested, databaseId: "
        << dbConfig.getDBId()
        << ", databasePath: "
        << dbConfig.getDBFilePath());
    std::vector<ucf::service::model::DBTableModel> tables{
        db::schema::UserContactTable{},
        db::schema::PersonContactTable{},
        db::schema::GroupContactTable{},
        db::schema::DepartmentGroupTable{},
        db::schema::TeamGroupTable{},
        db::schema::FolderGroupTable{},
        db::schema::ContactRelationTable{},
        db::schema::SettingsTable{},
        db::schema::ScreenshotSettingsTable{},
        db::schema::RecordingSettingsTable{},
        db::schema::CameraGroupTable{},
        db::schema::CameraTable{},
        db::schema::CameraDirectoryRelationTable{}
    };
    const auto result = dataWarehouseService->initializeDB(dbConfig, tables);
    if (result == InitializeDBResult::AlreadyExists)
    {
        // No ready event is repeated for an already open database.
        databaseInitialized(dbConfig.getDBId());
    }
    else if (result == InitializeDBResult::Failed)
    {
        mClientInfoModel->reportInitializationFailure(ClientInfoLoadError::DbInitializationFailed);
    }
}

void ClientInfoManager::databaseInitialized(const std::string& dbId)
{
    if (const auto myDbId = getSharedDBConfig().getDBId(); dbId != myDbId)
    {
        SERVICE_LOG_DEBUG(
            "Database-initialized notification ignored: unexpected database"
            ", databaseId: "
            << dbId);
        return;
    }
    mClientInfoModel->bindDatabase(dbId);

    SERVICE_LOG_DEBUG(
        "Loading client settings after database initialization"
        ", databaseId: "
        << dbId);
    loadSettings();
}

void ClientInfoManager::loadSettings()
{
    mClientInfoModel->loadSettings();
}

bool ClientInfoManager::isReady() const
{
    return mClientInfoModel->isReady();
}

void ClientInfoManager::setNotificationSink(std::weak_ptr<IClientInfoNotificationSink> sink)
{
    SinkNotifier::setNotificationSink(sink);
    mClientInfoModel->setNotificationSink(std::move(sink));
}

// ===== Path helpers =====

std::string ClientInfoManager::getDataStoragePath() const
{
    return getNativeDataStoragePath().string();
}

std::filesystem::path ClientInfoManager::getNativeDataStoragePath() const
{
    return ucf::utilities::FilePathUtils::joinPaths(
        ucf::utilities::SystemUtils::getBaseStorageDir(),
        AppInfo::APP_STORAGE_NAME,
        APP_DATA_FOLDER_NAME
    );
}

std::string ClientInfoManager::getLogStoragePath() const
{
    return ucf::utilities::FilePathUtils::joinPaths(
        ucf::utilities::SystemUtils::getBaseStorageDir(),
        AppInfo::APP_STORAGE_NAME,
        APP_LOG_FOLDER_NAME
    ).string();
}

std::string ClientInfoManager::getCrashStoragePath() const
{
    return ucf::utilities::FilePathUtils::joinPaths(
        ucf::utilities::SystemUtils::getBaseStorageDir(),
        AppInfo::APP_STORAGE_NAME,
        APP_CRASH_FOLDER_NAME
    ).string();
}

std::string ClientInfoManager::getHangStoragePath() const
{
    return ucf::utilities::FilePathUtils::joinPaths(
        ucf::utilities::SystemUtils::getBaseStorageDir(),
        AppInfo::APP_STORAGE_NAME,
        APP_HANG_FOLDER_NAME
    ).string();
}

static std::filesystem::path appCacheStoragePath()
{
    return ucf::utilities::FilePathUtils::joinPaths(
        ucf::utilities::SystemUtils::getBaseCacheDir(),
        AppInfo::APP_STORAGE_NAME,
        APP_CACHE_FOLDER_NAME
    );
}

std::string ClientInfoManager::getCacheStoragePath() const
{
    return ucf::utilities::FilePathUtils::utf8FromPath(appCacheStoragePath());
}

std::string ClientInfoManager::getTempStoragePath() const
{
    return (std::filesystem::temp_directory_path() / AppInfo::APP_STORAGE_NAME).string();
}

std::string ClientInfoManager::getExecutablePath() const
{
#if defined(__APPLE__)
    char buf[4096];
    uint32_t size = sizeof(buf);
    if (_NSGetExecutablePath(buf, &size) == 0) {
        return std::filesystem::canonical(buf).string();
    }
    return {};
#elif defined(__linux__)
    char buf[4096];
    auto len = readlink("/proc/self/exe", buf, sizeof(buf) - 1);
    if (len > 0) {
        buf[len] = '\0';
        return std::string(buf);
    }
    return {};
#elif defined(_WIN32)
    wchar_t buf[MAX_PATH];
    GetModuleFileNameW(nullptr, buf, MAX_PATH);
    return std::filesystem::path(buf).string();
#else
    return {};
#endif
}

std::string ClientInfoManager::getInstallDirectory() const
{
    auto execPath = std::filesystem::path(getExecutablePath());
    if (execPath.empty()) {
        return {};
    }
#if defined(__APPLE__)
    // macOS: execPath = /path/to/mainEntry.app/Contents/MacOS/mainEntry
    // Install directory is the .app bundle itself
    return execPath.parent_path().parent_path().parent_path().string();
#elif defined(_WIN32)
    // Windows packages place the executable directly in the application root.
    return execPath.parent_path().string();
#else
    // Linux: execPath = /install-root/bin/mainEntry.
    return execPath.parent_path().parent_path().string();
#endif
}

std::string ClientInfoManager::getMiniAppPackageStoragePath() const
{
    return ucf::utilities::FilePathUtils::joinPaths(
        std::filesystem::path(getDataStoragePath()),
        MINI_APP_ROOT_FOLDER_NAME,
        MINI_APP_PACKAGES_FOLDER_NAME
    ).string();
}

std::string ClientInfoManager::getMiniAppDataStoragePath() const
{
    return ucf::utilities::FilePathUtils::joinPaths(
        std::filesystem::path(getDataStoragePath()),
        MINI_APP_ROOT_FOLDER_NAME,
        MINI_APP_STORAGE_FOLDER_NAME
    ).string();
}

std::string ClientInfoManager::getMiniAppCacheStoragePath() const
{
    return ucf::utilities::FilePathUtils::utf8FromPath(
        appCacheStoragePath() / MINI_APP_ROOT_FOLDER_NAME);
}

}
