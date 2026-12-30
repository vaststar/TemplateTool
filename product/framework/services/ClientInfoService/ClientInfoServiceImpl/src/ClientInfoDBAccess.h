#pragma once

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>

#include <ucf/services/ClientInfoService/ClientInfoTypes.h>

namespace ucf::framework {
    class ICoreFramework;
    using ICoreFrameworkWPtr = std::weak_ptr<ICoreFramework>;
}

namespace ucf::service {

// Opens the shared database and provides persistence for language and theme.
// The Model owns settings state and decides how to handle missing values.
class ClientInfoDBAccess
{
public:
    using LoadLanguageCallback = std::function<void(std::optional<model::LanguageType>)>;
    using LoadThemeCallback    = std::function<void(std::optional<model::ThemeType>)>;

    explicit ClientInfoDBAccess(ucf::framework::ICoreFrameworkWPtr coreFramework);
    ~ClientInfoDBAccess() = default;
    ClientInfoDBAccess(const ClientInfoDBAccess&) = delete;
    ClientInfoDBAccess(ClientInfoDBAccess&&) = delete;
    ClientInfoDBAccess& operator=(const ClientInfoDBAccess&) = delete;
    ClientInfoDBAccess& operator=(ClientInfoDBAccess&&) = delete;

public:
    [[nodiscard]] std::optional<std::string> openSharedDatabase(const std::filesystem::path& appDataRoot) const;

    [[nodiscard]] std::optional<std::string> getSharedDatabaseId() const;

    void               setDatabaseId(const std::string& dbId);
    const std::string& getDatabaseId() const;

    // Returns true iff the fetch was dispatched (DBService + dbId both available).
    // On false, the callback is NOT invoked and the caller should treat as failure.
    bool loadLanguage(LoadLanguageCallback callback) const;
    bool loadTheme   (LoadThemeCallback    callback) const;

    // Best-effort persist; silently no-ops if DBService is gone.
    void saveLanguage(model::LanguageType languageType) const;
    void saveTheme   (model::ThemeType    themeType)    const;

private:
    const ucf::framework::ICoreFrameworkWPtr mCoreFrameworkWPtr;
    std::string                              mDatabaseId;
};

} // namespace ucf::service
