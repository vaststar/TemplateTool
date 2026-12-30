#pragma once

#include <atomic>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include <ucf/utilities/SinkNotifier/SinkNotifier.h>
#include <ucf/services/AccountService/AccountTypes.h>
#include <ucf/services/MiniAppService/MiniAppLaunchContext.h>
#include <ucf/services/MiniAppService/MiniAppManifest.h>

#include "MiniAppModel.h"
#include "MiniAppNotificationSink.h"

namespace ucf::framework {
    class ICoreFramework;
    using ICoreFrameworkWPtr = std::weak_ptr<ICoreFramework>;
}

namespace ucf::service {

class IClientInfoService;

/// Owns the active session and reports model changes through the sink.
class MiniAppManager final : public ucf::utilities::SinkNotifier<IMiniAppNotificationSink>
{
public:
    explicit MiniAppManager(ucf::framework::ICoreFrameworkWPtr coreFramework);
    ~MiniAppManager();
    MiniAppManager(const MiniAppManager&) = delete;
    MiniAppManager(MiniAppManager&&) = delete;
    MiniAppManager& operator=(const MiniAppManager&) = delete;
    MiniAppManager& operator=(MiniAppManager&&) = delete;

public:
    /// Scan the packages root from disk to build the initial in-memory
    /// snapshot, then notify the sink that the service is ready.
    void rescan();

    /// True once the first rescan() has completed.
    [[nodiscard]] bool isReady() const;

    void activate();
    void deactivate();
    void onUserSessionOpened(const AccountSession& session);
    [[nodiscard]] bool onUserSessionClosed(const AccountSession& session);

    [[nodiscard]] std::vector<model::MiniAppManifest> listInstalledApps() const;
    [[nodiscard]] std::optional<model::MiniAppManifest> getApp(const std::string& id) const;

    /// Install a package from a source directory. On success adds it to the
    /// in-memory snapshot and fires onMiniAppInstalled; on failure fires
    /// onMiniAppInstallFailed with the reason.
    void installFromDirectory(const std::string& sourceDirectory);

    /// Uninstall an app: removes its package and drops it from the in-memory
    /// snapshot. On success fires onMiniAppUninstalled; on failure fires
    /// onMiniAppUninstallFailed with the reason.
    void uninstall(const std::string& id);

    [[nodiscard]] std::string getAppPackageDir(const std::string& id) const;
    [[nodiscard]] std::string getAppStorageDir(const std::string& id) const;
    [[nodiscard]] std::string getAppCacheDir(const std::string& id) const;

    [[nodiscard]] std::optional<MiniAppLaunchContext> prepareLaunch(const std::string& appId) const;
    [[nodiscard]] bool isRuntimeSessionCurrent(const std::string& sessionId) const;

    /// Resolve the app's icon file to an absolute path from the manifest's
    /// package-relative icon field. Returns "" if there is no icon, the icon
    /// field is unsafe (absolute or contains ".."), or the file is missing.
    [[nodiscard]] std::string getAppIconPath(const std::string& id) const;

private:
    [[nodiscard]] std::shared_ptr<IClientInfoService> lockClientInfoService() const;
    [[nodiscard]] std::string appDataRoot() const;
    [[nodiscard]] std::optional<AccountSession> accountSession() const;
    [[nodiscard]] std::optional<AccountSession> selectedSession() const;
    [[nodiscard]] std::string accountAppDirectory(const std::string& id, MiniAppModel::DirectoryKind kind) const;

private:
    const ucf::framework::ICoreFrameworkWPtr mCoreFrameworkWPtr;
    const std::unique_ptr<MiniAppModel> mMiniAppModel;
    mutable std::mutex mMutex;
    std::optional<AccountSession> mSession;
    bool mAccountCallbacksEnabled = false;
    std::atomic<bool> mReady{false};
};

} // namespace ucf::service
