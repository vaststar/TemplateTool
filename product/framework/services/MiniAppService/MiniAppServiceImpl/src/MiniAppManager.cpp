#include "MiniAppManager.h"

#include <utility>
#include <variant>

#include <ucf/CoreFramework/ICoreFramework.h>
#include <ucf/services/AccountService/IAccountService.h>
#include <ucf/services/ClientInfoService/IClientInfoService.h>
#include <ucf/utilities/UUIDUtils/UUIDUtils.h>

#include "MiniAppServiceLogger.h"

namespace ucf::service {

namespace {
std::string currentPlatform()
{
#if defined(__APPLE__)
    return "macos";
#elif defined(_WIN32)
    return "windows";
#elif defined(__linux__)
    return "linux";
#else
    return "unknown";
#endif
}

bool sameSession(const UserSession& left, const UserSession& right)
{
    return left.sessionId == right.sessionId && left.userDataId == right.userDataId && left.dbId == right.dbId;
}

} // namespace

/////////////////////////////////////////////////////////////////////////////////////
////////////////////Start MiniAppManager Logic////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////

MiniAppManager::MiniAppManager(ucf::framework::ICoreFrameworkWPtr coreFramework)
    : mCoreFrameworkWPtr(coreFramework)
    , mMiniAppModel(std::make_unique<MiniAppModel>())
{
    SERVICE_LOG_DEBUG("MiniAppManager constructed, address: " << this);
}

MiniAppManager::~MiniAppManager()
{
    SERVICE_LOG_DEBUG("MiniAppManager destroying, address: " << this);
}

std::shared_ptr<IClientInfoService> MiniAppManager::lockClientInfoService() const
{
    if (const auto core = mCoreFrameworkWPtr.lock())
    {
        return core->getService<IClientInfoService>().lock();
    }
    return nullptr;
}

std::string MiniAppManager::appDataRoot() const
{
    const auto clientInfo = lockClientInfoService();
    return clientInfo ? clientInfo->getAppDataStoragePath() : std::string{};
}

std::optional<UserSession> MiniAppManager::accountSession() const
{
    if (const auto core = mCoreFrameworkWPtr.lock())
    {
        if (const auto account = core->getService<IAccountService>().lock())
        {
            return account->currentSession();
        }
    }
    return std::nullopt;
}

void MiniAppManager::activate()
{
    std::lock_guard lock(mMutex);
    mAccountCallbacksEnabled = true;
}

void MiniAppManager::deactivate()
{
    std::lock_guard lock(mMutex);
    mAccountCallbacksEnabled = false;
    mSession.reset();
}

void MiniAppManager::onUserSessionOpened(const UserSession& session)
{
    std::lock_guard lock(mMutex);
    if (!mAccountCallbacksEnabled || mSession || session.sessionId.empty() || session.dbId.empty()
        || !utilities::UUIDUtils::isValidUUID(session.userDataId))
    {
        return;
    }
    if (const auto current = accountSession(); current && sameSession(*current, session))
    {
        mSession = session;
    }
}

bool MiniAppManager::onUserSessionClosed(const UserSession& session)
{
    std::lock_guard lock(mMutex);
    if (!mSession || !sameSession(*mSession, session))
    {
        return false;
    }
    mSession.reset();
    return true;
}

std::optional<UserSession> MiniAppManager::selectedSession() const
{
    std::lock_guard lock(mMutex);
    if (mSession)
    {
        if (const auto current = accountSession(); current && sameSession(*current, *mSession))
        {
            return mSession;
        }
    }
    return std::nullopt;
}

bool MiniAppManager::isRuntimeSessionCurrent(const std::string& sessionId) const
{
    const auto session = selectedSession();
    return session && session->sessionId == sessionId;
}

void MiniAppManager::rescan()
{
    mMiniAppModel->rescan(appDataRoot());
    mReady.store(true);
    notifySink(&IMiniAppNotificationSink::onMiniAppServiceReady);
}

bool MiniAppManager::isReady() const
{
    return mReady.load();
}

std::vector<model::MiniAppManifest> MiniAppManager::listInstalledApps() const
{
    return mMiniAppModel->listInstalledApps();
}

std::optional<model::MiniAppManifest> MiniAppManager::getApp(const std::string& id) const
{
    return mMiniAppModel->getApp(id);
}

void MiniAppManager::installFromDirectory(const std::string& sourceDirectory)
{
    const auto result = mMiniAppModel->installFromDirectory(appDataRoot(), sourceDirectory);
    if (const auto* app = std::get_if<model::MiniAppManifest>(&result))
    {
        notifySink(&IMiniAppNotificationSink::onMiniAppInstalled, *app);
        return;
    }
    notifySink(&IMiniAppNotificationSink::onMiniAppInstallFailed, std::get<MiniAppInstallError>(result));
}

void MiniAppManager::uninstall(const std::string& id)
{
    if (const auto error = mMiniAppModel->uninstall(appDataRoot(), id))
    {
        notifySink(&IMiniAppNotificationSink::onMiniAppUninstallFailed, *error);
        return;
    }
    notifySink(&IMiniAppNotificationSink::onMiniAppUninstalled, id);
}

std::string MiniAppManager::getAppPackageDir(const std::string& id) const
{
    return mMiniAppModel->getAppPackageDir(appDataRoot(), id);
}

std::string MiniAppManager::getAppStorageDir(const std::string& id) const
{
    return accountAppDirectory(id, MiniAppModel::DirectoryKind::Storage);
}

std::string MiniAppManager::getAppCacheDir(const std::string& id) const
{
    return accountAppDirectory(id, MiniAppModel::DirectoryKind::Cache);
}

std::string MiniAppManager::accountAppDirectory(const std::string& id, MiniAppModel::DirectoryKind kind) const
{
    const auto session = selectedSession();
    if (!session)
    {
        return {};
    }
    const auto clientInfo = lockClientInfoService();
    if (!clientInfo)
    {
        return {};
    }

    const auto root = kind == MiniAppModel::DirectoryKind::Cache
        ? clientInfo->getAppCacheStoragePath() : clientInfo->getAppDataStoragePath();
    auto directory = mMiniAppModel->prepareUserDataDirectory(root, session->userDataId, id, kind);
    if (!directory.empty() && !isRuntimeSessionCurrent(session->sessionId))
    {
        return {};
    }
    return directory;
}

std::optional<MiniAppLaunchContext> MiniAppManager::prepareLaunch(const std::string& appId) const
{
    const auto session = selectedSession();
    if (!session)
    {
        return std::nullopt;
    }
    const auto clientInfo = lockClientInfoService();
    if (!clientInfo)
    {
        return std::nullopt;
    }

    const auto root = clientInfo->getAppDataStoragePath();
    auto package = mMiniAppModel->resolveInstalledPackage(root, appId);
    if (!package)
    {
        return std::nullopt;
    }
    auto hostAppVersion = clientInfo->getApplicationVersion().toString();
    auto webViewDataFolder = mMiniAppModel->prepareUserDataDirectory(
        root, session->userDataId, appId, MiniAppModel::DirectoryKind::WebView);
    if (webViewDataFolder.empty() || !isRuntimeSessionCurrent(session->sessionId))
    {
        return std::nullopt;
    }

    const auto& app = package->manifest;
    return MiniAppLaunchContext{
        .appId = app.id,
        .appName = app.name,
        .entry = app.entry.empty() ? "index.html" : app.entry,
        .packageDir = std::move(package->directory),
        .webViewDataFolder = std::move(webViewDataFolder),
        .permissions = app.permissions,
        .sessionId = session->sessionId,
        .hostAppVersion = std::move(hostAppVersion),
        .platform = currentPlatform(),
    };
}

std::string MiniAppManager::getAppIconPath(const std::string& id) const
{
    return mMiniAppModel->getAppIconPath(appDataRoot(), id);
}

/////////////////////////////////////////////////////////////////////////////////////
////////////////////Finish MiniAppManager Logic///////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////

} // namespace ucf::service
