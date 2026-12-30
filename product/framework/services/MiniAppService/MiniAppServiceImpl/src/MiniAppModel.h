#pragma once

#include <mutex>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include <ucf/services/MiniAppService/MiniAppManifest.h>

namespace ucf::service {

enum class MiniAppInstallError;
enum class MiniAppUninstallError;

class MiniAppModel final
{
public:
    enum class DirectoryKind { Storage, Cache, WebView };

    struct InstalledPackage
    {
        model::MiniAppManifest manifest;
        std::string directory;
    };

    void rescan(const std::string& appDataRoot);
    [[nodiscard]] std::vector<model::MiniAppManifest> listInstalledApps() const;
    [[nodiscard]] std::optional<model::MiniAppManifest> getApp(const std::string& appId) const;

    [[nodiscard]] std::variant<model::MiniAppManifest, MiniAppInstallError> installFromDirectory(
        const std::string& appDataRoot, const std::string& sourceDirectory);
    [[nodiscard]] std::optional<MiniAppUninstallError> uninstall(
        const std::string& appDataRoot, const std::string& appId);

    [[nodiscard]] std::string getAppPackageDir(const std::string& appDataRoot, const std::string& appId) const;
    [[nodiscard]] std::string getAppIconPath(const std::string& appDataRoot, const std::string& appId) const;
    [[nodiscard]] std::optional<InstalledPackage> resolveInstalledPackage(
        const std::string& appDataRoot, const std::string& appId) const;
    [[nodiscard]] std::string prepareUserDataDirectory(const std::string& root, const std::string& userId,
                                                       const std::string& appId, DirectoryKind kind) const;

private:
    // Serialize filesystem mutations and scans without holding the catalog lock during IO.
    mutable std::mutex mPackageMutex;
    mutable std::mutex mCatalogMutex;
    std::vector<model::MiniAppManifest> mInstalledApps;
};

} // namespace ucf::service
