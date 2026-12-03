#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>

#include <ucf/services/FeatureSettingsService/FeatureSettingsModel.h>

namespace ucf::framework {
    class ICoreFramework;
    using ICoreFrameworkWPtr = std::weak_ptr<ICoreFramework>;
}

namespace ucf::service {

class FeatureSettingsDBAccess;

// The manager serializes access to the stored settings. Database loads produce
// values separately so the manager can validate the session before applying them.
class FeatureSettingsModel final
{
public:
    struct Settings
    {
        std::optional<model::ScreenshotFeatureSettings> screenshot;
        std::optional<model::RecordingFeatureSettings> recording;
    };

    explicit FeatureSettingsModel(ucf::framework::ICoreFrameworkWPtr coreFramework);
    ~FeatureSettingsModel();

    model::ScreenshotFeatureSettings getScreenshotSettings(const std::string& userId) const;
    model::RecordingFeatureSettings getRecordingSettings(const std::string& userId) const;
    bool updateScreenshotSettings(const std::string& userId, const std::string& dbId,
                                  const model::ScreenshotFeatureSettings& settings);
    bool updateRecordingSettings(const std::string& userId, const std::string& dbId,
                                 const model::RecordingFeatureSettings& settings);

    void loadSettings(const std::string& dbId, std::function<void(Settings)> completed) const;
    void applyLoadedSettings(const std::string& userId, Settings settings);
    void eraseSettings(const std::string& userId);

private:
    std::unordered_map<std::string, Settings> mUserSettings;
    const std::unique_ptr<FeatureSettingsDBAccess> mDBAccess;
};

} // namespace ucf::service
