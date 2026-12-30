#include "MiniAppModel.h"

#include <filesystem>
#include <fstream>
#include <sstream>
#include <system_error>
#include <utility>

#include <ucf/utilities/FilePathUtils/FilePathUtils.h>
#include <ucf/utilities/JsonUtils/JsonValue.h>

#include <ucf/services/MiniAppService/IMiniAppServiceCallback.h>

#include "MiniAppServiceLogger.h"

namespace fs = std::filesystem;

namespace ucf::service {

namespace {
constexpr auto kManifestFileName = "manifest.json";

bool isPathSegment(const std::string& value)
{
    return !value.empty() && value != "." && value != ".."
        && value.find_first_of("/\\:") == std::string::npos
        && value.find('\0') == std::string::npos
        && value.back() != '.' && value.back() != ' ';
}

std::string readFileUtf8(const fs::path& file)
{
    std::ifstream in(file, std::ios::binary);
    if (!in)
    {
        return {};
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

// Reject icon paths that are empty, absolute, or escape the package directory.
bool isSafeRelativeIcon(const std::string& icon)
{
    if (icon.empty())
    {
        return false;
    }
    const fs::path rel = ucf::utilities::FilePathUtils::pathFromUtf8(icon);
    if (rel.is_absolute())
    {
        return false;
    }
    for (const auto& part : rel)
    {
        if (part == "..")
        {
            return false;
        }
    }
    return true;
}

std::string packagesRoot(const std::string& appDataRoot)
{
    const auto dataRoot = utilities::FilePathUtils::pathFromUtf8(appDataRoot);
    if (dataRoot.is_absolute())
    {
        return utilities::FilePathUtils::utf8FromPath(dataRoot / "shared" / "mini_app" / "packages");
    }
    SERVICE_LOG_WARN("packagesRoot unavailable: app data path unavailable");
    return {};
}

std::optional<model::MiniAppManifest> loadManifest(
    const std::string& packageDir, const std::string& expectedId)
{
    const fs::path manifestPath =
        ucf::utilities::FilePathUtils::joinPaths(ucf::utilities::FilePathUtils::pathFromUtf8(packageDir), kManifestFileName);

    std::error_code ec;
    if (!fs::exists(manifestPath, ec) || ec)
    {
        SERVICE_LOG_WARN("Skip package '" << expectedId << "': missing manifest.json");
        return std::nullopt;
    }

    const std::string content = readFileUtf8(manifestPath);
    if (content.empty())
    {
        SERVICE_LOG_WARN("Skip package '" << expectedId << "': manifest.json is empty or unreadable");
        return std::nullopt;
    }

    const auto json = ucf::utilities::JsonValue::parse(content);
    if (!json.isObject())
    {
        SERVICE_LOG_WARN("Skip package '" << expectedId << "': manifest.json is not a JSON object");
        return std::nullopt;
    }

    model::MiniAppManifest manifest;
    manifest.id          = json.get("id").asString().value_or("");
    manifest.name        = json.get("name").asString().value_or("");
    manifest.version     = json.get("version").asString().value_or("");
    manifest.description = json.get("description").asString().value_or("");
    manifest.entry       = json.get("entry").asString().value_or("");
    manifest.icon        = json.get("icon").asString().value_or("");

    const auto permissions = json.get("permissions");
    if (permissions.isArray())
    {
        for (const auto& permission : permissions)
        {
            if (auto value = permission.asString())
            {
                manifest.permissions.push_back(*value);
            }
        }
    }

    // Validation: required fields present, and id must match the directory name
    // to guarantee the appId namespace is the sandbox boundary.
    if (manifest.id.empty() || manifest.name.empty() || manifest.version.empty())
    {
        SERVICE_LOG_WARN("Skip package '" << expectedId << "': missing required field(s) id/name/version");
        return std::nullopt;
    }
    if (!isPathSegment(manifest.id) || manifest.id != expectedId)
    {
        SERVICE_LOG_WARN("Skip package '" << expectedId << "': manifest id '" << manifest.id
                                          << "' does not match directory name");
        return std::nullopt;
    }

    SERVICE_LOG_INFO(
        "Mini-app manifest loaded, name: "
        << manifest.name
        << ", id: "
        << manifest.id
        << ", version: "
        << manifest.version);
    return manifest;
}
} // namespace

void MiniAppModel::rescan(const std::string& appDataRoot)
{
    std::lock_guard packageLock(mPackageMutex);
    const std::string root = packagesRoot(appDataRoot);

    std::vector<model::MiniAppManifest> scanned;
    if (!root.empty())
    {
        const fs::path rootPath = ucf::utilities::FilePathUtils::pathFromUtf8(root);
        std::error_code ec;
        if (fs::exists(rootPath, ec) && fs::is_directory(rootPath, ec))
        {
            for (const auto& entry : fs::directory_iterator(rootPath, ec))
            {
                if (ec)
                {
                    SERVICE_LOG_WARN("rescan: error iterating packages root: " << ec.message());
                    break;
                }
                if (!entry.is_directory(ec) || ec)
                {
                    continue;
                }
                const std::string id = ucf::utilities::FilePathUtils::utf8FromPath(entry.path().filename());
                const std::string packageDir = ucf::utilities::FilePathUtils::utf8FromPath(entry.path());
                if (auto manifest = loadManifest(packageDir, id))
                {
                    scanned.push_back(std::move(*manifest));
                }
            }
        }
    }

    {
        std::lock_guard lock(mCatalogMutex);
        mInstalledApps = std::move(scanned);
        std::ostringstream names;
        for (const auto& app : mInstalledApps)
        {
            names << (names.tellp() > 0 ? ", " : "") << app.name << "(" << app.id << ")";
        }
        SERVICE_LOG_INFO("rescan: " << mInstalledApps.size() << " installed mini-app(s): ["
                                    << names.str() << "]");
    }
}

std::vector<model::MiniAppManifest> MiniAppModel::listInstalledApps() const
{
    std::lock_guard lock(mCatalogMutex);
    return mInstalledApps;
}

std::optional<model::MiniAppManifest> MiniAppModel::getApp(const std::string& id) const
{
    std::lock_guard lock(mCatalogMutex);
    for (const auto& app : mInstalledApps)
    {
        if (app.id == id)
        {
            return app;
        }
    }
    return std::nullopt;
}

std::variant<model::MiniAppManifest, MiniAppInstallError> MiniAppModel::installFromDirectory(
    const std::string& appDataRoot, const std::string& sourceDirectory)
{
    SERVICE_LOG_INFO("install: source directory: " << sourceDirectory);
    if (sourceDirectory.empty())
    {
        SERVICE_LOG_ERROR("install failed: empty source directory");
        return MiniAppInstallError::SourceNotFound;
    }

    const fs::path srcPath = ucf::utilities::FilePathUtils::pathFromUtf8(sourceDirectory);
    std::error_code ec;
    if (!fs::exists(srcPath, ec) || !fs::is_directory(srcPath, ec) || ec)
    {
        SERVICE_LOG_ERROR("install failed: source directory does not exist: " << sourceDirectory);
        return MiniAppInstallError::SourceNotFound;
    }

    const std::string srcId = ucf::utilities::FilePathUtils::utf8FromPath(srcPath.filename());
    auto manifest = loadManifest(sourceDirectory, srcId);
    if (!manifest)
    {
        SERVICE_LOG_ERROR("install failed: invalid manifest in source directory: " << sourceDirectory);
        return MiniAppInstallError::InvalidManifest;
    }

    std::lock_guard packageLock(mPackageMutex);
    const std::string root = packagesRoot(appDataRoot);
    if (root.empty())
    {
        SERVICE_LOG_ERROR("install failed: packages root unavailable");
        return MiniAppInstallError::StorageUnavailable;
    }
    if (!ucf::utilities::FilePathUtils::EnsureDirectoryExists(ucf::utilities::FilePathUtils::pathFromUtf8(root)))
    {
        SERVICE_LOG_ERROR("install failed: cannot create packages root: " << root);
        return MiniAppInstallError::StorageUnavailable;
    }

    const fs::path destPath =
        ucf::utilities::FilePathUtils::joinPaths(ucf::utilities::FilePathUtils::pathFromUtf8(root), manifest->id);
    if (fs::exists(destPath, ec))
    {
        SERVICE_LOG_ERROR("install failed: app already installed: '" << manifest->name
                                                                     << "' (id:" << manifest->id << ")");
        return MiniAppInstallError::AlreadyInstalled;
    }

    fs::copy(srcPath, destPath, fs::copy_options::recursive, ec);
    if (ec)
    {
        SERVICE_LOG_ERROR("install failed: copy error for '" << manifest->name << "' (id:" << manifest->id
                                                             << "): " << ec.message());
        fs::remove_all(destPath, ec);
        return MiniAppInstallError::CopyFailed;
    }

    {
        std::lock_guard lock(mCatalogMutex);
        mInstalledApps.push_back(*manifest);
    }

    SERVICE_LOG_INFO("installed mini-app '" << manifest->name << "' (id:" << manifest->id
                                            << ", version:" << manifest->version << ")");
    return std::move(*manifest);
}

std::optional<MiniAppUninstallError> MiniAppModel::uninstall(
    const std::string& appDataRoot, const std::string& id)
{
    if (id.empty())
    {
        SERVICE_LOG_ERROR("uninstall failed: empty id");
        return MiniAppUninstallError::NotInstalled;
    }
    std::lock_guard packageLock(mPackageMutex);
    const auto app = getApp(id);
    if (!app)
    {
        SERVICE_LOG_WARN("uninstall: app not installed: " << id);
        return MiniAppUninstallError::NotInstalled;
    }
    const std::string appName = app->name;
    SERVICE_LOG_INFO("uninstall: '" << appName << "' (id:" << id << ")");

    std::error_code ec;

    // The package directory is the source of truth for "installed"; if it
    // cannot be removed the app is still installed, so treat this as failure.
    const std::string packageDir = getAppPackageDir(appDataRoot, id);
    if (!packageDir.empty())
    {
        const fs::path path = ucf::utilities::FilePathUtils::pathFromUtf8(packageDir);
        if (fs::exists(path, ec))
        {
            fs::remove_all(path, ec);
            if (ec)
            {
                SERVICE_LOG_ERROR("uninstall: failed to remove package dir '" << packageDir
                                                                              << "': " << ec.message());
                return MiniAppUninstallError::RemoveFailed;
            }
        }
    }

    {
        std::lock_guard lock(mCatalogMutex);
        std::erase_if(mInstalledApps, [&id](const model::MiniAppManifest& app) { return app.id == id; });
    }

    SERVICE_LOG_INFO("uninstalled mini-app '" << appName << "' (id:" << id << ")");
    return std::nullopt;
}

std::string MiniAppModel::getAppPackageDir(const std::string& appDataRoot, const std::string& id) const
{
    if (!isPathSegment(id))
    {
        return {};
    }
    const std::string root = packagesRoot(appDataRoot);
    if (root.empty())
    {
        return {};
    }
    return ucf::utilities::FilePathUtils::utf8FromPath(
        ucf::utilities::FilePathUtils::joinPaths(ucf::utilities::FilePathUtils::pathFromUtf8(root), id));
}

std::string MiniAppModel::getAppIconPath(const std::string& appDataRoot, const std::string& id) const
{
    const auto app = getApp(id);
    if (!app || !isSafeRelativeIcon(app->icon))
    {
        return {};
    }

    const std::string packageDir = getAppPackageDir(appDataRoot, id);
    if (packageDir.empty())
    {
        return {};
    }

    const fs::path iconPath = ucf::utilities::FilePathUtils::joinPaths(
        ucf::utilities::FilePathUtils::pathFromUtf8(packageDir), app->icon);

    std::error_code ec;
    if (!fs::exists(iconPath, ec) || !fs::is_regular_file(iconPath, ec) || ec)
    {
        SERVICE_LOG_WARN("getAppIconPath: icon file missing for '" << app->name << "' (id:" << id
                                                                   << "): " << app->icon);
        return {};
    }
    return ucf::utilities::FilePathUtils::utf8FromPath(iconPath);
}

std::optional<MiniAppModel::InstalledPackage> MiniAppModel::resolveInstalledPackage(
    const std::string& appDataRoot, const std::string& appId) const
{
    std::lock_guard packageLock(mPackageMutex);
    auto app = getApp(appId);
    if (!app)
    {
        return std::nullopt;
    }

    auto packageDir = getAppPackageDir(appDataRoot, appId);
    std::error_code ec;
    if (packageDir.empty() || !fs::is_directory(utilities::FilePathUtils::pathFromUtf8(packageDir), ec))
    {
        return std::nullopt;
    }

    return InstalledPackage{std::move(*app), std::move(packageDir)};
}

std::string MiniAppModel::prepareUserDataDirectory(const std::string& root, const std::string& userId,
                                                   const std::string& appId, DirectoryKind kind) const
{
    if (!isPathSegment(userId) || !isPathSegment(appId))
    {
        return {};
    }

    const auto base = utilities::FilePathUtils::pathFromUtf8(root);
    if (!base.is_absolute())
    {
        return {};
    }
    std::error_code ec;
    const auto canonicalRoot = fs::weakly_canonical(base, ec);
    if (ec)
    {
        return {};
    }

    auto directory = canonicalRoot / "users" / utilities::FilePathUtils::pathFromUtf8(userId) / "mini_app";
    if (kind != DirectoryKind::Cache)
    {
        directory /= "storage";
    }
    directory /= utilities::FilePathUtils::pathFromUtf8(appId);
    if (kind == DirectoryKind::WebView)
    {
        directory /= "webview";
    }
    // Reject links in the account-specific path, including links to other accounts.
    if (fs::weakly_canonical(directory, ec) != directory || ec)
    {
        return {};
    }
    fs::create_directories(directory, ec);
    return !ec ? utilities::FilePathUtils::utf8FromPath(directory) : std::string{};
}

} // namespace ucf::service
