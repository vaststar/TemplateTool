#pragma once

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <ucf/utilities/NotificationHelper/INotificationHelper.h>
#include <ucf/services/ServiceDeclaration/IService.h>
#include <ucf/services/MiniAppService/MiniAppManifest.h>
#include <ucf/services/MiniAppService/MiniAppLaunchContext.h>
#include <ucf/services/MiniAppService/IMiniAppServiceCallback.h>

namespace ucf::framework {
    class ICoreFramework;
    using ICoreFrameworkWPtr = std::weak_ptr<ICoreFramework>;
}

namespace ucf::service {

/// Framework service that owns the mini-app domain: discovering installed
/// packages, parsing/validating their manifests, installing/uninstalling
/// packages, and exposing each app's isolated package/storage/cache
/// directories. It does NOT render anything — the UI/rendering layer consumes
/// this service for metadata and paths.
class IMiniAppService
    : public IService
    , public virtual ucf::utilities::INotificationHelper<IMiniAppServiceCallback>
{
public:
    IMiniAppService() = default;
    IMiniAppService(const IMiniAppService&) = delete;
    IMiniAppService(IMiniAppService&&) = delete;
    IMiniAppService& operator=(const IMiniAppService&) = delete;
    IMiniAppService& operator=(IMiniAppService&&) = delete;
    virtual ~IMiniAppService() = default;

public:
    /// Whether the initial package scan has completed. Consumers can read
    /// listInstalledApps() directly once true; otherwise they should subscribe
    /// and wait for IMiniAppServiceCallback::onMiniAppServiceReady().
    [[nodiscard]] virtual bool isReady() const = 0;

    /// Return the manifests of all currently installed mini-apps.
    /// Result reflects the last scan; invalid packages are skipped.
    [[nodiscard]] virtual std::vector<model::MiniAppManifest> listInstalledApps() const = 0;

    /// Look up a single installed app by id. Returns nullopt if not installed.
    [[nodiscard]] virtual std::optional<model::MiniAppManifest> getApp(const std::string& id) const = 0;

    /// Install a mini-app by copying a source directory (which must contain a
    /// valid manifest.json) into <packages>/<id>/. The outcome is reported
    /// asynchronously via IMiniAppServiceCallback: onMiniAppInstalled on
    /// success, or onMiniAppInstallFailed with a reason on failure.
    virtual void installFromDirectory(const std::string& sourceDirectory) = 0;

    /// Remove the shared package while retaining each user's runtime data.
    /// The outcome is reported via IMiniAppServiceCallback: onMiniAppUninstalled
    /// on success, or onMiniAppUninstallFailed with a reason on failure.
    virtual void uninstall(const std::string& id) = 0;

    /// Absolute path of the app's read-only package directory
    /// (<packages>/<id>). Empty string if id is invalid.
    [[nodiscard]] virtual std::string getAppPackageDir(const std::string& id) const = 0;

    /// Absolute path of the app's private, persistent storage directory
    /// Lazily created for the current account. Empty when unavailable.
    [[nodiscard]] virtual std::string getAppStorageDir(const std::string& id) const = 0;

    /// Absolute path of the current account's purgeable cache directory.
    /// Lazily created. Empty when unavailable.
    [[nodiscard]] virtual std::string getAppCacheDir(const std::string& id) const = 0;

    /// Resolve the launch configuration for an installed app in the current session.
    [[nodiscard]] virtual std::optional<MiniAppLaunchContext> prepareLaunch(const std::string& appId) const = 0;
    [[nodiscard]] virtual bool isRuntimeSessionCurrent(const std::string& sessionId) const = 0;

    /// Absolute path of the app's icon file, resolved from the manifest's
    /// (package-relative) icon field. Returns an empty string if the app has no
    /// icon, the icon field is unsafe (absolute or escapes the package dir), or
    /// the file does not exist. Callers should fall back to a placeholder.
    [[nodiscard]] virtual std::string getAppIconPath(const std::string& id) const = 0;
};

} // namespace ucf::service
