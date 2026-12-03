#include "FeatureSettingsModel.h"

#include <atomic>
#include <utility>

#include "FeatureSettingsDBAccess.h"

namespace ucf::service {

FeatureSettingsModel::FeatureSettingsModel(ucf::framework::ICoreFrameworkWPtr coreFramework)
    : mDBAccess(std::make_unique<FeatureSettingsDBAccess>(std::move(coreFramework)))
{
}

FeatureSettingsModel::~FeatureSettingsModel() = default;

model::ScreenshotFeatureSettings FeatureSettingsModel::getScreenshotSettings(const std::string& userId) const
{
    const auto it = mUserSettings.find(userId);
    return it != mUserSettings.end() && it->second.screenshot
        ? *it->second.screenshot : model::ScreenshotFeatureSettings{};
}

model::RecordingFeatureSettings FeatureSettingsModel::getRecordingSettings(const std::string& userId) const
{
    const auto it = mUserSettings.find(userId);
    return it != mUserSettings.end() && it->second.recording
        ? *it->second.recording : model::RecordingFeatureSettings{};
}

bool FeatureSettingsModel::updateScreenshotSettings(const std::string& userId, const std::string& dbId,
                                                     const model::ScreenshotFeatureSettings& settings)
{
    mUserSettings[userId].screenshot = settings;
    return mDBAccess->saveScreenshotSettings(dbId, settings);
}

bool FeatureSettingsModel::updateRecordingSettings(const std::string& userId, const std::string& dbId,
                                                    const model::RecordingFeatureSettings& settings)
{
    mUserSettings[userId].recording = settings;
    return mDBAccess->saveRecordingSettings(dbId, settings);
}

void FeatureSettingsModel::loadSettings(const std::string& dbId, std::function<void(Settings)> completed) const
{
    struct Load
    {
        Settings settings;
        std::atomic<int> remaining{2};
    };
    const auto load = std::make_shared<Load>();
    const auto finish = [load, completed = std::move(completed)] {
        if (load->remaining.fetch_sub(1) == 1)
        {
            completed(std::move(load->settings));
        }
    };
    mDBAccess->loadScreenshotSettings(dbId, [load, finish](auto settings) {
        load->settings.screenshot = std::move(settings);
        finish();
    });
    mDBAccess->loadRecordingSettings(dbId, [load, finish](auto settings) {
        load->settings.recording = std::move(settings);
        finish();
    });
}

void FeatureSettingsModel::applyLoadedSettings(const std::string& userId, Settings settings)
{
    auto& current = mUserSettings[userId];
    // A write accepted during loading takes precedence over the read result.
    if (!current.screenshot)
    {
        current.screenshot = std::move(settings.screenshot);
    }
    if (!current.recording)
    {
        current.recording = std::move(settings.recording);
    }
}

void FeatureSettingsModel::eraseSettings(const std::string& userId)
{
    mUserSettings.erase(userId);
}

} // namespace ucf::service
