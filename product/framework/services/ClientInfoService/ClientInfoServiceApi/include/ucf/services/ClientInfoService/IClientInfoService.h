#pragma once

#include <functional>
#include <vector>
#include <memory>
#include <optional>
#include <string>
#include <ucf/utilities/NotificationHelper/INotificationHelper.h>

#include <ucf/services/ServiceDeclaration/IService.h>
#include <ucf/services/ClientInfoService/ClientInfoTypes.h>
#include <ucf/services/ClientInfoService/IClientInfoServiceCallback.h>

namespace ucf::framework{
    class ICoreFramework;
    using ICoreFrameworkWPtr = std::weak_ptr<ICoreFramework>;
}

namespace ucf::service{

class IClientInfoService: public IService, public virtual ucf::utilities::INotificationHelper<IClientInfoServiceCallback>
{
public:
    IClientInfoService() = default;
    IClientInfoService(const IClientInfoService&) = delete;
    IClientInfoService(IClientInfoService&&) = delete;
    IClientInfoService& operator=(const IClientInfoService&) = delete;
    IClientInfoService& operator=(IClientInfoService&&) = delete;
    virtual ~IClientInfoService() = default;
public:
    [[nodiscard]] virtual model::Version getApplicationVersion() const = 0;

    [[nodiscard]] virtual model::ProductInfo getProductInfo() const = 0;

    [[nodiscard]] virtual model::LanguageType getApplicationLanguage() const = 0;
    virtual void setApplicationLanguage(model::LanguageType languageType) = 0;
    [[nodiscard]] virtual std::vector<model::LanguageType> getSupportedLanguages() const = 0;

    virtual void setCurrentThemeType(model::ThemeType themeType) = 0;
    [[nodiscard]] virtual model::ThemeType getCurrentThemeType() const = 0;
    [[nodiscard]] virtual std::vector<model::ThemeType> getSupportedThemeTypes() const = 0;

    // Returns the application data directory encoded as UTF-8.
    [[nodiscard]] virtual std::string getAppDataStoragePath() const = 0;
    [[nodiscard]] virtual std::string getAppLogStoragePath() const = 0;
    [[nodiscard]] virtual std::string getAppCrashStoragePath() const = 0;
    [[nodiscard]] virtual std::string getAppHangStoragePath() const = 0;
    [[nodiscard]] virtual std::string getAppCacheStoragePath() const = 0;
    [[nodiscard]] virtual std::string getAppTempStoragePath() const = 0;

    [[nodiscard]] virtual std::string getExecutablePath() const = 0;
    [[nodiscard]] virtual std::string getInstallDirectory() const = 0;

    // Call after registering shared database callbacks. The first successful call
    // publishes onSharedDatabaseReady and starts loading the language and theme.
    // An initialization failure is reported through onClientInfoLoadFailed.
    virtual void initializeAppClient() = 0;

    // True once language/theme have been populated from the DB. Late subscribers
    // should check this on registration; if true, read settings directly because
    // onClientInfoReady will not be re-fired.
    [[nodiscard]] virtual bool isClientInfoReady() const = 0;

    // The registered warehouse ID of the open shared database, when available.
    [[nodiscard]] virtual std::optional<std::string> getSharedDatabaseId() const = 0;
};
}
