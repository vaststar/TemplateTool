#pragma once

#include <cstddef>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>

#include <ucf/services/AccountService/AccountTypes.h>
#include <ucf/services/FeatureSettingsService/FeatureSettingsModel.h>

namespace ucf::framework {
    class ICoreFramework;
    using ICoreFrameworkWPtr = std::weak_ptr<ICoreFramework>;
}

namespace ucf::service {

class FeatureSettingsModel;

class FeatureSettingsManager final : public std::enable_shared_from_this<FeatureSettingsManager>
{
public:
    explicit FeatureSettingsManager(ucf::framework::ICoreFrameworkWPtr coreFramework);
    ~FeatureSettingsManager();
    FeatureSettingsManager(const FeatureSettingsManager&) = delete;
    FeatureSettingsManager(FeatureSettingsManager&&) = delete;
    FeatureSettingsManager& operator=(const FeatureSettingsManager&) = delete;
    FeatureSettingsManager& operator=(FeatureSettingsManager&&) = delete;

    model::ScreenshotFeatureSettings getScreenshotSettings() const;
    bool updateScreenshotSettings(const model::ScreenshotFeatureSettings& settings,
                                  const std::function<void()>& changed);

    model::RecordingFeatureSettings getRecordingSettings() const;
    bool updateRecordingSettings(const model::RecordingFeatureSettings& settings,
                                 const std::function<void()>& changed);

    void activate();
    void deactivate();
    void onUserSessionOpened(const AccountSession& session, std::function<void()> ready);
    void onUserSessionClosed(const AccountSession& session);

private:
    std::optional<AccountSession> accountSession() const;
    std::optional<AccountSession> selectedSettingsLocked() const;
    void clearSelectionLocked();
    bool isSelected(const AccountSession& session) const;
    void loadSettings(const AccountSession& session, std::size_t attempt, std::function<void()> ready);

    template <typename Settings, typename Update>
    bool updateSettings(const Settings& settings, Update update, const std::function<void()>& changed);

    const ucf::framework::ICoreFrameworkWPtr mCoreFrameworkWPtr;
    const std::unique_ptr<FeatureSettingsModel> mModel;
    mutable std::mutex mMutex;
    bool mActive = false;
    std::optional<AccountSession> mSession;
    std::size_t mLoadAttempt = 0;
};

} // namespace ucf::service
