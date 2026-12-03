#include "MiniAppRuntimeAgent.h"
#include "LoggerDefine.h"

#include <algorithm>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "RuntimeRequestInterceptor.h"
#include "RuntimeResourceResolver.h"
#include "MiniAppSdk.h"
#include <ucf/agents/MiniAppRuntimeAgent/MiniAppRuntimeAgentFactory.h>
#include <ucf/infrastructure/WebViewEngine/WebViewFactory.h>
#include <ucf/utilities/JsonUtils/JsonValue.h>

namespace ucf::agents {
namespace {

std::string trimLeadingSlashes(const std::string& input)
{
    size_t pos = 0;
    while (pos < input.size() && input[pos] == '/')
    {
        ++pos;
    }
    return input.substr(pos);
}

std::string wrapDispatch(const std::string& json)
{
    const std::string jsLiteral = ucf::utilities::JsonValue(json).dump();
    return "if(window.__miniapp){window.__miniapp._dispatch(JSON.parse(" + jsLiteral + "));}";
}

} // namespace

class RuntimeWebViewCallback : public ucf::infrastructure::webview::IWebViewCallback
{
public:
    explicit RuntimeWebViewCallback(std::weak_ptr<MiniAppRuntimeAgent> owner)
        : m_owner(std::move(owner))
    {
    }

    void onUrlChanged(const std::string& url) override;
    void onTitleChanged(const std::string& title) override;
    void onLoadFinished(bool success) override;
    void onLoadFailed(int errorCode, const std::string& errorMsg) override;
    void onScriptMessage(const std::string& channel, const std::string& payload) override;
    void onWebViewReady() override;

private:
    std::weak_ptr<MiniAppRuntimeAgent> m_owner;
};

class MiniAppRuntimeAgent::Impl
{
public:
    MiniAppRuntimeAgentConfig config;
    std::shared_ptr<ucf::infrastructure::webview::IWebView> webView;
    std::shared_ptr<RuntimeWebViewCallback> callback;
    std::shared_ptr<RuntimeRequestInterceptor> runtimeInterceptor;
    ucf::infrastructure::webview::InterceptorId runtimeInterceptorId = 0;
    MiniAppBridgeCore bridgeCore;
    std::mutex mutex;
    bool initialized = false;
    bool ready = false;
    bool pendingLoadEntry = false;
};

void RuntimeWebViewCallback::onUrlChanged(const std::string& url)
{
    if (const auto owner = m_owner.lock())
    {
        owner->onWebViewUrlChanged(url);
    }
}

void RuntimeWebViewCallback::onTitleChanged(const std::string& title)
{
    if (const auto owner = m_owner.lock())
    {
        owner->onWebViewTitleChanged(title);
    }
}

void RuntimeWebViewCallback::onLoadFinished(bool success)
{
    if (const auto owner = m_owner.lock())
    {
        owner->onWebViewLoadFinished(success);
    }
}

void RuntimeWebViewCallback::onLoadFailed(int errorCode, const std::string& errorMsg)
{
    if (const auto owner = m_owner.lock())
    {
        owner->onWebViewLoadFailed(errorCode, errorMsg);
    }
}

void RuntimeWebViewCallback::onScriptMessage(const std::string& channel, const std::string& payload)
{
    if (const auto owner = m_owner.lock())
    {
        owner->onWebViewScriptMessage(channel, payload);
    }
}

void RuntimeWebViewCallback::onWebViewReady()
{
    if (const auto owner = m_owner.lock())
    {
        owner->onWebViewReady();
    }
}

MiniAppRuntimeAgent::MiniAppRuntimeAgent()
    : m_impl(std::make_unique<Impl>())
{
    MINI_APP_RUNTIME_AGENT_LOG_DEBUG("MiniAppRuntimeAgent constructing, address: " << this);
    MINI_APP_RUNTIME_AGENT_LOG_DEBUG("MiniAppRuntimeAgent constructed, address: " << this);
}

MiniAppRuntimeAgent::~MiniAppRuntimeAgent()
{
    MINI_APP_RUNTIME_AGENT_LOG_DEBUG("MiniAppRuntimeAgent destroying, address: " << this);
    shutdown();
    MINI_APP_RUNTIME_AGENT_LOG_DEBUG("MiniAppRuntimeAgent destructor body finished, address: " << this);
}

bool MiniAppRuntimeAgent::initialize(const MiniAppRuntimeAgentConfig& config)
{
    MINI_APP_RUNTIME_AGENT_LOG_INFO("MiniAppRuntimeAgent initialization started, address: " << this);

    bool fireReady = false;
    {
        std::lock_guard<std::mutex> lock(m_impl->mutex);
        if (m_impl->initialized)
        {
            MINI_APP_RUNTIME_AGENT_LOG_DEBUG(
                "MiniAppRuntimeAgent initialization skipped: agent is already initialized, address: "
                << this);
            return false;
        }

        m_impl->config = config;
        m_impl->webView = ucf::infrastructure::webview::createWebView();
        if (!m_impl->webView)
        {
            MINI_APP_RUNTIME_AGENT_LOG_ERROR(
                "MiniAppRuntimeAgent initialization failed: unable to create WebView, address: "
                << this);
            return false;
        }

        ucf::infrastructure::webview::WebViewInitOptions options;
        if (!config.appScheme.empty())
        {
            options.customSchemes.push_back(config.appScheme);
        }
        options.userDataFolder = config.userDataFolder;
        options.documentStartScripts.emplace_back(miniAppSdkJs());
        options.documentStartScripts.insert(options.documentStartScripts.end(),
                                            config.documentStartScripts.begin(),
                                            config.documentStartScripts.end());

        options.scriptChannels.push_back(config.bridgeChannel);

        // Engine-level network access control. Semantics mirror the former host
        // allow-list: a non-empty allow-list is exclusive; an empty list falls
        // back to allowNetworkByDefault. Only remote protocols are affected, and
        // the engine defers readiness until the rules are installed (fail-closed).
        if (!config.allowedNetworkHosts.empty() || !config.allowNetworkByDefault)
        {
            ucf::infrastructure::webview::NetworkAccessPolicy policy;
            policy.defaultAction = ucf::infrastructure::webview::NetworkAccessPolicy::DefaultAction::Block;
            policy.allowedHosts = config.allowedNetworkHosts;
            options.networkPolicy = std::move(policy);
        }

        if (!m_impl->webView->initialize(options))
        {
            MINI_APP_RUNTIME_AGENT_LOG_ERROR(
                "MiniAppRuntimeAgent initialization failed: WebView initialization failed, address: "
                << this);
            return false;
        }

        m_impl->callback = std::make_shared<RuntimeWebViewCallback>(weak_from_this());
        m_impl->webView->registerCallback(m_impl->callback);

        auto resolver = std::make_shared<RuntimeResourceResolver>(config.appId, config.packageDir, config.appScheme);
        m_impl->runtimeInterceptor = std::make_shared<RuntimeRequestInterceptor>(resolver);
        m_impl->runtimeInterceptorId = m_impl->webView->addRequestInterceptor(m_impl->runtimeInterceptor);

        // Deliver outbound bridge messages into the page. The sink captures a
        // web-view copy so replies fired while the agent lock is held do not
        // re-enter the agent's mutex.
        auto webViewForSink = m_impl->webView;
        m_impl->bridgeCore.setMessageSink([webViewForSink](const std::string& json) {
            if (webViewForSink)
            {
                webViewForSink->evaluateJavaScript(wrapDispatch(json));
            }
        });
        m_impl->bridgeCore.setGrantedPermissions(config.grantedPermissions);

        m_impl->initialized = true;

        // Synchronous back-ends (e.g. the current WkWebView / stub) are already
        // ready here; async back-ends will drive readiness via onWebViewReady().
        if (m_impl->webView->isReady())
        {
            m_impl->ready = true;
            fireReady = true;
        }
    }

    if (fireReady)
    {
        fireNotification(&IMiniAppRuntimeAgentCallback::onReadyChanged, true);
    }

    MINI_APP_RUNTIME_AGENT_LOG_INFO(
        "MiniAppRuntimeAgent initialization finished, WebView ready: "
        << fireReady
        << ", address: " << this);
    return true;
}

void MiniAppRuntimeAgent::shutdown()
{
    MINI_APP_RUNTIME_AGENT_LOG_INFO("MiniAppRuntimeAgent shutdown started, address: " << this);

    bool fireNotReady = false;
    {
        std::lock_guard<std::mutex> lock(m_impl->mutex);
        if (!m_impl->initialized)
        {
            MINI_APP_RUNTIME_AGENT_LOG_DEBUG(
                "MiniAppRuntimeAgent shutdown skipped: agent is not initialized, address: "
                << this);
            return;
        }

        if (m_impl->webView && m_impl->callback)
        {
            m_impl->webView->unRegisterCallback(m_impl->callback);
        }
        if (m_impl->webView && m_impl->runtimeInterceptorId != 0)
        {
            m_impl->webView->removeRequestInterceptor(m_impl->runtimeInterceptorId);
            m_impl->runtimeInterceptorId = 0;
        }

        m_impl->bridgeCore.clearHandlers();
        m_impl->bridgeCore.setMessageSink(nullptr);
        m_impl->bridgeCore.setGrantedPermissions({});

        m_impl->runtimeInterceptor.reset();
        m_impl->callback.reset();
        m_impl->webView.reset();

        fireNotReady = m_impl->ready;
        m_impl->ready = false;
        m_impl->initialized = false;
        m_impl->pendingLoadEntry = false;
    }

    if (fireNotReady)
    {
        fireNotification(&IMiniAppRuntimeAgentCallback::onReadyChanged, false);
    }

    MINI_APP_RUNTIME_AGENT_LOG_INFO("MiniAppRuntimeAgent shutdown finished, address: " << this);
}

bool MiniAppRuntimeAgent::isReady() const
{
    std::lock_guard<std::mutex> lock(m_impl->mutex);
    return m_impl->ready;
}

void MiniAppRuntimeAgent::loadEntry()
{
    std::lock_guard<std::mutex> lock(m_impl->mutex);
    if (!m_impl->webView)
    {
        return;
    }

    // The engine may still be installing the network access-control rules
    // (fail-closed). Defer the load until onWebViewReady() fires so the first
    // navigation is already governed by them.
    if (!m_impl->ready)
    {
        m_impl->pendingLoadEntry = true;
        return;
    }

    m_impl->webView->loadUrl(buildEntryUrlLocked());
}

std::string MiniAppRuntimeAgent::buildEntryUrlLocked() const
{
    const std::string& entry = m_impl->config.entry.empty() ? std::string("index.html") : m_impl->config.entry;
    if (entry.find("://") != std::string::npos)
    {
        return entry;
    }

    const std::string scheme = m_impl->config.appScheme.empty() ? std::string("app") : m_impl->config.appScheme;
    return scheme + "://" + m_impl->config.appId + "/" + trimLeadingSlashes(entry);
}

void MiniAppRuntimeAgent::postEvent(const std::string& eventName, const JsonValue& data)
{
    // Route through the bridge core: it owns the outbound sink and produces a
    // well-formed {type:"event"} envelope, and has its own mutex so we avoid
    // re-entering the agent lock.
    m_impl->bridgeCore.postEvent(eventName, data);
}

void MiniAppRuntimeAgent::registerBridgeHandler(std::shared_ptr<IBridgeMethodHandler> handler)
{
    std::lock_guard<std::mutex> lock(m_impl->mutex);
    m_impl->bridgeCore.registerHandler(std::move(handler));
}

ucf::infrastructure::webview::NativeHostHandle MiniAppRuntimeAgent::nativeHostHandle() const
{
    std::lock_guard<std::mutex> lock(m_impl->mutex);
    if (!m_impl->webView)
    {
        return 0;
    }
    return m_impl->webView->nativeHostHandle();
}

void MiniAppRuntimeAgent::onWebViewReady()
{
    bool fireReady = false;
    bool doPendingLoad = false;
    std::string pendingUrl;
    {
        std::lock_guard<std::mutex> lock(m_impl->mutex);
        if (m_impl->initialized && !m_impl->ready)
        {
            m_impl->ready = true;
            fireReady = true;

            if (m_impl->pendingLoadEntry && m_impl->webView)
            {
                m_impl->pendingLoadEntry = false;
                pendingUrl = buildEntryUrlLocked();
                doPendingLoad = true;
            }
        }
    }
    if (fireReady)
    {
        MINI_APP_RUNTIME_AGENT_LOG_INFO("MiniAppRuntimeAgent WebView readiness finished, address: "
                                        << this);
        fireNotification(&IMiniAppRuntimeAgentCallback::onReadyChanged, true);
    }
    if (doPendingLoad)
    {
        std::lock_guard<std::mutex> lock(m_impl->mutex);
        if (m_impl->webView)
        {
            m_impl->webView->loadUrl(pendingUrl);
        }
    }
}

void MiniAppRuntimeAgent::onWebViewUrlChanged(const std::string& url)
{
    fireNotification(&IMiniAppRuntimeAgentCallback::onUrlChanged, url);
}

void MiniAppRuntimeAgent::onWebViewTitleChanged(const std::string& title)
{
    fireNotification(&IMiniAppRuntimeAgentCallback::onTitleChanged, title);
}

void MiniAppRuntimeAgent::onWebViewLoadFinished(bool success)
{
    fireNotification(&IMiniAppRuntimeAgentCallback::onLoadFinished, success);
}

void MiniAppRuntimeAgent::onWebViewLoadFailed(int errorCode, const std::string& errorMessage)
{
    fireNotification(&IMiniAppRuntimeAgentCallback::onLoadFailed, errorCode, errorMessage);
}

void MiniAppRuntimeAgent::onWebViewScriptMessage(const std::string& channel, const std::string& payload)
{
    bool isBridge = false;
    {
        std::lock_guard<std::mutex> lock(m_impl->mutex);
        isBridge = (channel == m_impl->config.bridgeChannel);
    }
    // bridgeCore has its own mutex; dispatch outside the agent lock so a handler
    // that synchronously calls back into the agent does not deadlock.
    if (isBridge)
    {
        m_impl->bridgeCore.onInboundMessage(payload);
    }
}

std::shared_ptr<IMiniAppRuntimeAgent> createMiniAppRuntimeAgent()
{
    return std::make_shared<MiniAppRuntimeAgent>();
}

} // namespace ucf::agents
