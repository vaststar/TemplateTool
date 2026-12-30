#include "ClientInfoManager.h"

#include <filesystem>
#include <utility>

#include <appVersion.h>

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

ClientInfoManager::ClientInfoManager(ucf::framework::ICoreFrameworkWPtr coreFramework)
    : mCoreFrameworkWPtr(std::move(coreFramework))
    , mClientInfoModel(std::make_unique<ClientInfoModel>(mCoreFrameworkWPtr))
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

// ===== Startup =====

void ClientInfoManager::initializeAppClient()
{
    const auto dbId = mClientInfoModel->openSharedDatabase(getNativeDataStoragePath());
    if (!dbId)
    {
        notifySink(&IClientInfoNotificationSink::onClientInfoLoadFailed, ClientInfoLoadError::DbInitializationFailed);
        return;
    }
    if (!mSharedDatabaseReady.exchange(true))
    {
        notifySink(&IClientInfoNotificationSink::onSharedDatabaseReady, *dbId);
        mClientInfoModel->loadSharedDatabaseSettings(*dbId);
    }
}

std::optional<std::string> ClientInfoManager::getSharedDatabaseId() const
{
    return mClientInfoModel->getSharedDatabaseId();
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

}
