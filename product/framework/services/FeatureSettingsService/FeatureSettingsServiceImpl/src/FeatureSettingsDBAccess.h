#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>

#include <ucf/services/FeatureSettingsService/FeatureSettingsModel.h>

namespace ucf::framework {
    class ICoreFramework;
    using ICoreFrameworkWPtr = std::weak_ptr<ICoreFramework>;
}

namespace ucf::service {

class FeatureSettingsDBAccess final
{
public:
    explicit FeatureSettingsDBAccess(framework::ICoreFrameworkWPtr coreFramework);

    void loadScreenshotSettings(const std::string& dbId,
        std::function<void(std::optional<model::ScreenshotFeatureSettings>)> completed) const;
    void loadRecordingSettings(const std::string& dbId,
        std::function<void(std::optional<model::RecordingFeatureSettings>)> completed) const;

    bool saveScreenshotSettings(const std::string& dbId, const model::ScreenshotFeatureSettings& settings) const;
    bool saveRecordingSettings(const std::string& dbId, const model::RecordingFeatureSettings& settings) const;

private:
    const framework::ICoreFrameworkWPtr mCoreFrameworkWPtr;
};

} // namespace ucf::service
