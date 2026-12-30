#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <string>

#include <ucf/services/ClientInfoService/ClientInfoTypes.h>
#include <ucf/utilities/SinkNotifier/SinkNotifier.h>

#include "ClientInfoNotificationSink.h"

namespace ucf::framework {
    class ICoreFramework;
    using ICoreFrameworkWPtr = std::weak_ptr<ICoreFramework>;
}

namespace ucf::service {

class ClientInfoDBAccess;

// Owns ClientInfoDBAccess and coordinates database startup and settings loading.
// Reports initialization and load results via the sink.
class ClientInfoModel : public ucf::utilities::SinkNotifier<IClientInfoNotificationSink>
{
public:
    explicit ClientInfoModel(ucf::framework::ICoreFrameworkWPtr coreFramework);
    ~ClientInfoModel();
    ClientInfoModel(const ClientInfoModel&) = delete;
    ClientInfoModel(ClientInfoModel&&) = delete;
    ClientInfoModel& operator=(const ClientInfoModel&) = delete;
    ClientInfoModel& operator=(ClientInfoModel&&) = delete;

public:
    // ===== Read =====
    model::LanguageType getLanguage() const;
    model::ThemeType    getTheme()    const;
    bool                isReady()     const;

    // ===== Write (memory → DB → sink) =====
    void setLanguage(model::LanguageType languageType);
    void setTheme   (model::ThemeType    themeType);

    // ===== Startup =====
    [[nodiscard]] std::optional<std::string> openSharedDatabase(const std::filesystem::path& appDataRoot) const;
    void loadSharedDatabaseSettings(const std::string& dbId);
    [[nodiscard]] std::optional<std::string> getSharedDatabaseId() const;

private:
    void bindDatabase(const std::string& dbId);
    void loadSettings();
    void finishLoadSuccess();
    void finishLoadFailure(ClientInfoLoadError error);

    enum class LoadStage : std::uint8_t {
        Uninit,    // bindDatabase has not been called.
        DbBound,   // bindDatabase done; load not started.
        Loading,   // Async DB queries in flight.
        Ready,     // Both chunks succeeded.
        Failed,    // Load failed (retryable).
    };

private:
    const std::unique_ptr<ClientInfoDBAccess> mDBAccess;

    std::atomic<model::LanguageType>          mLanguage{model::LanguageType::CHINESE_SIMPLIFIED};
    std::atomic<model::ThemeType>             mTheme{model::ThemeType::SystemDefault};
    std::atomic<LoadStage>                    mLoadStage{LoadStage::Uninit};

    std::once_flag                          mDatabaseBinding;
};

} // namespace ucf::service
