#pragma once

#include <cstdint>
#include <memory>
#include <mutex>
#include <string>

#include <ucf/agents/MiniAppRuntimeAgent/IMiniAppRuntimeAgent.h>
#include <ucf/services/MiniAppService/IMiniAppServiceCallback.h>

#include <commonhead/utilities/VMNotificationHelper/VMNotificationHelper.h>
#include <commonhead/viewmodels/MiniAppRuntimeViewModel/IMiniAppRuntimeViewModel.h>

namespace ucf::service {
    class IMiniAppService;
}

namespace commonHead::viewModels {
class MiniAppRuntimeViewModel: public virtual IMiniAppRuntimeViewModel,
                               public virtual commonHead::utilities::VMNotificationHelper<IMiniAppRuntimeViewModelCallback>,
                               public ucf::service::IMiniAppServiceCallback,
                               public std::enable_shared_from_this<MiniAppRuntimeViewModel>
{
public:
    explicit MiniAppRuntimeViewModel(commonHead::ICommonHeadFrameworkWptr commonHeadFramework);
    MiniAppRuntimeViewModel(const MiniAppRuntimeViewModel&) = delete;
    MiniAppRuntimeViewModel(MiniAppRuntimeViewModel&&) = delete;
    MiniAppRuntimeViewModel& operator=(const MiniAppRuntimeViewModel&) = delete;
    MiniAppRuntimeViewModel& operator=(MiniAppRuntimeViewModel&&) = delete;
    ~MiniAppRuntimeViewModel() override;

public:
    std::string getViewModelName() const override;
    void start(const std::string& appId) override;
    void stop() override;
    bool isReady() const override;
    bool isRuntimeCurrent() const override;
    std::uintptr_t nativeHostHandle() const override;

protected:
    void init() override;

private:
    class AgentObserver;
    void onMiniAppSessionEnded(const std::string& sessionId) override;
    bool isGenerationCurrent(std::uint64_t generation) const;
    std::shared_ptr<ucf::agents::IMiniAppRuntimeAgent> currentAgent() const;
    std::shared_ptr<ucf::service::IMiniAppService> lockMiniAppService() const;

    mutable std::mutex mMutex;
    std::shared_ptr<ucf::agents::IMiniAppRuntimeAgent> mAgent;
    std::shared_ptr<AgentObserver> mAgentObserver;
    std::string mAppId;
    std::string mSessionId;
    std::uint64_t mGeneration = 0;
};
} // namespace commonHead::viewModels
