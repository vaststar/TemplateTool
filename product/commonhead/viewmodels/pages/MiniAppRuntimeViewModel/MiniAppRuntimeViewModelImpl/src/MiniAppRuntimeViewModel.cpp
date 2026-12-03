#include "MiniAppRuntimeViewModel.h"
#include "LoggerDefine.h"

#include <utility>

#include <ucf/agents/MiniAppRuntimeAgent/IMiniAppRuntimeAgentCallback.h>
#include <ucf/agents/MiniAppRuntimeAgent/MiniAppRuntimeAgentFactory.h>
#include <ucf/services/MiniAppService/IMiniAppService.h>

#include <commonhead/CommonHeadFramework/ICommonHeadFramework.h>
#include <commonhead/ServiceLocator/IServiceLocator.h>
#include <commonhead/viewmodels/MiniAppRuntimeViewModel/MiniAppRuntimeViewModelCreator.h>

#include "SystemBridgeHandler.h"

namespace commonHead::viewModels {

class MiniAppRuntimeViewModel::AgentObserver final : public ucf::agents::IMiniAppRuntimeAgentCallback
{
public:
    AgentObserver(std::weak_ptr<MiniAppRuntimeViewModel> owner, std::uint64_t generation)
        : mOwner(std::move(owner)), mGeneration(generation)
    {
    }

    void onReadyChanged(bool ready) override
    { forward(&IMiniAppRuntimeViewModelCallback::onReadyChanged, ready); }
    void onLoadFinished(bool success) override
    { forward(&IMiniAppRuntimeViewModelCallback::onLoadFinished, success); }
    void onLoadFailed(int errorCode, const std::string& errorMessage) override
    { forward(&IMiniAppRuntimeViewModelCallback::onLoadFailed, errorCode, errorMessage); }
    void onTitleChanged(const std::string& title) override
    { forward(&IMiniAppRuntimeViewModelCallback::onTitleChanged, title); }
    void onUrlChanged(const std::string& url) override
    { forward(&IMiniAppRuntimeViewModelCallback::onUrlChanged, url); }

private:
    template <typename Callback, typename... Args>
    void forward(Callback callback, Args&&... args)
    {
        if (auto owner = mOwner.lock(); owner && owner->isGenerationCurrent(mGeneration))
        {
            owner->fireNotification(callback, std::forward<Args>(args)...);
        }
    }

    const std::weak_ptr<MiniAppRuntimeViewModel> mOwner;
    const std::uint64_t mGeneration;
};

namespace impl {

std::shared_ptr<IMiniAppRuntimeViewModel>
createMiniAppRuntimeViewModel(commonHead::ICommonHeadFrameworkWptr commonHeadFramework)
{
    return std::make_shared<MiniAppRuntimeViewModel>(commonHeadFramework);
}

} // namespace impl

MiniAppRuntimeViewModel::MiniAppRuntimeViewModel(commonHead::ICommonHeadFrameworkWptr commonHeadFramework)
    : IMiniAppRuntimeViewModel(commonHeadFramework)
{
    MINI_APP_RUNTIME_VIEW_MODEL_LOG_DEBUG("MiniAppRuntimeViewModel constructed, address: " << this);
}

MiniAppRuntimeViewModel::~MiniAppRuntimeViewModel()
{
    MINI_APP_RUNTIME_VIEW_MODEL_LOG_DEBUG("MiniAppRuntimeViewModel destroying, address: " << this);
    stop();
}

std::string MiniAppRuntimeViewModel::getViewModelName() const
{
    return "MiniAppRuntimeViewModel";
}

void MiniAppRuntimeViewModel::init()
{
    // The runtime is created lazily in start(); nothing to do at construction.
}

std::shared_ptr<ucf::service::IMiniAppService> MiniAppRuntimeViewModel::lockMiniAppService() const
{
    if (auto framework = getCommonHeadFramework().lock())
    {
        if (auto locator = framework->getServiceLocator())
        {
            return locator->getMiniAppService().lock();
        }
    }
    return nullptr;
}

void MiniAppRuntimeViewModel::start(const std::string& appId)
{
    {
        std::lock_guard<std::mutex> lock(mMutex);
        if (mAgent || !mSessionId.empty())
        {
            MINI_APP_RUNTIME_VIEW_MODEL_LOG_WARN("MiniAppRuntimeViewModel::start already started id=" << mAppId);
            return;
        }
    }

    // Everything below (service lookups, agent creation, initialize, loadEntry)
    // runs without mMutex: the agent may synchronously fire callbacks that
    // re-enter this view model, and holding the non-recursive mutex across those
    // calls would self-deadlock.
    auto service = lockMiniAppService();
    if (!service)
    {
        MINI_APP_RUNTIME_VIEW_MODEL_LOG_ERROR("MiniAppRuntimeViewModel::start mini-app service not available");
        return;
    }

    service->registerCallback(shared_from_this());
    const auto launch = service->prepareLaunch(appId);
    if (!launch || launch->sessionId.empty() || launch->webViewDataFolder.empty())
    {
        MINI_APP_RUNTIME_VIEW_MODEL_LOG_WARN("MiniAppRuntimeViewModel::start launch unavailable id=" << appId);
        return;
    }

    ucf::agents::MiniAppRuntimeAgentConfig config;
    config.appId = launch->appId;
    config.packageDir = launch->packageDir;
    config.userDataFolder = launch->webViewDataFolder;
    config.entry = launch->entry;
    config.grantedPermissions = launch->permissions;

    auto agent = ucf::agents::createMiniAppRuntimeAgent();
    if (!agent)
    {
        MINI_APP_RUNTIME_VIEW_MODEL_LOG_ERROR("MiniAppRuntimeViewModel::start failed to create runtime agent");
        return;
    }

    std::uint64_t generation;
    {
        std::lock_guard<std::mutex> lock(mMutex);
        if (mAgent || !mSessionId.empty() || !service->isRuntimeSessionCurrent(launch->sessionId))
        {
            return;
        }
        mSessionId = launch->sessionId;
        generation = ++mGeneration;
    }

    auto observer = std::make_shared<AgentObserver>(weak_from_this(), generation);
    agent->registerCallback(observer);
    agent->registerBridgeHandler(std::make_shared<SystemBridgeHandler>(SystemBridgeHandler::Info{
        .appId = launch->appId,
        .appName = launch->appName,
        .appVersion = launch->hostAppVersion,
        .platform = launch->platform
    }));

    const bool initialized = agent->initialize(config);
    bool accepted = false;
    {
        std::lock_guard<std::mutex> lock(mMutex);
        if (generation == mGeneration)
        {
            accepted = initialized && service->isRuntimeSessionCurrent(mSessionId);
            if (accepted)
            {
                mAgent = agent;
                mAgentObserver = std::move(observer);
                mAppId = launch->appId;
            }
            else
            {
                mSessionId.clear();
                ++mGeneration;
            }
        }
    }
    if (!accepted)
    {
        if (!initialized)
        {
            MINI_APP_RUNTIME_VIEW_MODEL_LOG_ERROR("MiniAppRuntimeViewModel::start initialize failed id=" << appId);
        }
        agent->shutdown();
        return;
    }

    MINI_APP_RUNTIME_VIEW_MODEL_LOG_INFO("MiniAppRuntimeViewModel::start id=" << launch->appId
                        << " entry=" << config.entry);
    if (isGenerationCurrent(generation))
    {
        agent->loadEntry();
    }
}

void MiniAppRuntimeViewModel::stop()
{
    std::shared_ptr<ucf::agents::IMiniAppRuntimeAgent> agent;
    std::string appId;
    {
        std::lock_guard<std::mutex> lock(mMutex);
        agent = std::move(mAgent);
        mAgentObserver.reset();
        appId = std::move(mAppId);
        mSessionId.clear();
        ++mGeneration;
    }
    if (agent)
    {
        MINI_APP_RUNTIME_VIEW_MODEL_LOG_INFO("MiniAppRuntimeViewModel::stop id=" << appId);
        agent->shutdown();
    }
}

bool MiniAppRuntimeViewModel::isReady() const
{
    const auto agent = currentAgent();
    return agent && agent->isReady();
}

bool MiniAppRuntimeViewModel::isRuntimeCurrent() const
{
    return static_cast<bool>(currentAgent());
}

std::uintptr_t MiniAppRuntimeViewModel::nativeHostHandle() const
{
    const auto agent = currentAgent();
    return agent ? static_cast<std::uintptr_t>(agent->nativeHostHandle()) : 0;
}

std::shared_ptr<ucf::agents::IMiniAppRuntimeAgent> MiniAppRuntimeViewModel::currentAgent() const
{
    const auto service = lockMiniAppService();
    std::lock_guard<std::mutex> lock(mMutex);
    if (!mSessionId.empty() && service && service->isRuntimeSessionCurrent(mSessionId))
    {
        return mAgent;
    }
    return nullptr;
}

bool MiniAppRuntimeViewModel::isGenerationCurrent(std::uint64_t generation) const
{
    const auto service = lockMiniAppService();
    std::lock_guard<std::mutex> lock(mMutex);
    return generation == mGeneration && !mSessionId.empty() && service && service->isRuntimeSessionCurrent(mSessionId);
}

void MiniAppRuntimeViewModel::onMiniAppSessionEnded(const std::string& sessionId)
{
    {
        std::lock_guard<std::mutex> lock(mMutex);
        if (sessionId.empty() || sessionId != mSessionId)
        {
            return;
        }
        mSessionId.clear();
        ++mGeneration;
    }

    // Invalidate callbacks immediately. The host shuts the native agent down
    // on the GUI thread before destroying its window.
    fireNotification(&IMiniAppRuntimeViewModelCallback::onRuntimeInvalidated);
}

} // namespace commonHead::viewModels
