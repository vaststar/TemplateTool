#include "WkWebView.h"
#include "InterceptorDispatcher.h"
#include "WebViewContentPolicy.h"
#include "WebViewSchemeUtils.h"

#if defined(Q_OS_MACOS) || defined(__APPLE__)

#import <AppKit/AppKit.h>
#import <CommonCrypto/CommonDigest.h>
#import <WebKit/WebKit.h>

#include <string>
#include <sstream>
#include <algorithm>
#include <cstdint>
#include <optional>
#include <vector>

// Objective-C bridge: handles WKWebView callbacks and delegates them to the C++ WkWebView.
// Must be declared at global scope, not inside namespace.
@interface WkWebViewHelper : NSObject <WKNavigationDelegate, WKUIDelegate, WKScriptMessageHandler, WKURLSchemeHandler>
@property (nonatomic, assign) void* backend;  // void* to avoid circular C++/Obj-C dependency
// Custom-scheme tasks currently in flight, retained here so they stay valid
// while their resource is resolved off the main thread. Only touched on the
// main thread (WebKit calls start/stopURLSchemeTask there), so no lock needed.
@property (nonatomic, strong) NSMutableSet* activeTasks;
// Deliver a resolved InterceptResult to a task. Called on the main thread only.
- (void)deliverResult:(const ucf::infrastructure::webview::InterceptResult&)result
               toTask:(id<WKURLSchemeTask>)urlSchemeTask;
@end

namespace ucf::infrastructure::webview {
class WkWebView;
class IWebViewCallback;
} // forward declarations

namespace {

// FNV-1a hash of the rule JSON, used as a stable WKContentRuleListStore
// identifier so identical policies are compiled once and reused across runs.
std::string stableRuleIdentifier(const std::string& json)
{
    return "miniapp.netpolicy." +
           ucf::infrastructure::webview::content_policy::ruleListHashHex(json);
}

NSUUID* persistentDataStoreIdentifier(const std::string& folder)
{
    NSString* path = [[NSString stringWithUTF8String:folder.c_str()] stringByStandardizingPath];
    if (![path isAbsolutePath])
    {
        return nil;
    }
    NSData* pathData = [path dataUsingEncoding:NSUTF8StringEncoding];
    unsigned char digest[CC_SHA256_DIGEST_LENGTH];
    CC_SHA256(pathData.bytes, static_cast<CC_LONG>(pathData.length), digest);
    uuid_t identifier;
    std::copy_n(digest, sizeof(identifier), identifier);
    // Mark the deterministic hash as a custom UUID with the RFC variant.
    identifier[6] = (identifier[6] & 0x0f) | 0x80;
    identifier[8] = (identifier[8] & 0x3f) | 0x80;
    return [[[NSUUID alloc] initWithUUIDBytes:identifier] autorelease];
}

} // namespace


namespace {

// Serialize a JavaScript evaluation result (id) into a JSON string.
std::string jsonStringFromJSResult(id result)
{
    if (!result || [result isKindOfClass:[NSNull class]])
    {
        return "null";
    }
    // NSJSONWritingFragmentsAllowed permits scalar top-level values (macOS 10.15+).
    NSData* data = [NSJSONSerialization dataWithJSONObject:result
                                                  options:NSJSONWritingFragmentsAllowed
                                                    error:nil];
    if (data)
    {
        return std::string(static_cast<const char*>(data.bytes), data.length);
    }
    return std::string([[result description] UTF8String] ?: "");
}

// Shared concurrent queue for resolving custom-scheme resources off the main
// thread (reads happen in parallel; delivery is hopped back to the main queue).
dispatch_queue_t resolveQueue()
{
    static dispatch_queue_t queue =
        dispatch_queue_create("com.miniapp.webview.resolve", DISPATCH_QUEUE_CONCURRENT);
    return queue;
}

} // namespace

@implementation WkWebViewHelper

- (void)webView:(WKWebView*)webView didStartProvisionalNavigation:(WKNavigation*)navigation
{
    (void)webView;
    (void)navigation;
    if (self.backend)
    {
        auto* backendPtr = static_cast<ucf::infrastructure::webview::WkWebView*>(self.backend);
        NSURL* url = webView.URL;
        std::string urlStr = url ? std::string(url.absoluteString.UTF8String) : "";
        backendPtr->emitNavigationStarted(urlStr);
    }
}

- (void)webView:(WKWebView*)webView didFinishNavigation:(WKNavigation*)navigation
{
    (void)webView;
    (void)navigation;
    if (self.backend)
    {
        auto* backendPtr = static_cast<ucf::infrastructure::webview::WkWebView*>(self.backend);
        backendPtr->emitLoadFinished(true);
    }
}

- (void)webView:(WKWebView*)webView didFailNavigation:(WKNavigation*)navigation withError:(NSError*)error
{
    (void)webView;
    (void)navigation;
    if (self.backend)
    {
        auto* backendPtr = static_cast<ucf::infrastructure::webview::WkWebView*>(self.backend);
        int code = static_cast<int>(error.code);
        std::string message = error.localizedDescription.UTF8String ?: "";
        backendPtr->emitLoadFailed(code, message);
        backendPtr->emitLoadFinished(false);
    }
}

- (void)webView:(WKWebView*)webView didFailProvisionalNavigation:(WKNavigation*)navigation withError:(NSError*)error
{
    (void)webView;
    (void)navigation;
    if (self.backend)
    {
        auto* backendPtr = static_cast<ucf::infrastructure::webview::WkWebView*>(self.backend);
        int code = static_cast<int>(error.code);
        std::string message = error.localizedDescription.UTF8String ?: "";
        backendPtr->emitLoadFailed(code, message);
        backendPtr->emitLoadFinished(false);
    }
}

- (void)webView:(WKWebView*)webView didCommitNavigation:(WKNavigation*)navigation
{
    (void)webView;
    (void)navigation;
    if (self.backend && webView.URL)
    {
        auto* backendPtr = static_cast<ucf::infrastructure::webview::WkWebView*>(self.backend);
        std::string url = std::string(webView.URL.absoluteString.UTF8String);
        backendPtr->emitUrlChanged(url);
    }
}

- (WKWebView*)webView:(WKWebView*)webView
    createWebViewWithConfiguration:(WKWebViewConfiguration*)configuration
               forNavigationAction:(WKNavigationAction*)navigationAction
                    windowFeatures:(WKWindowFeatures*)windowFeatures
{
    (void)configuration;
    (void)windowFeatures;
    // Embedded container with no separate window: load target=_blank /
    // window.open requests into the current web view instead of dropping them.
    if (!navigationAction.targetFrame)
    {
        [webView loadRequest:navigationAction.request];
    }
    return nil;
}

- (void)observeValueForKeyPath:(NSString*)keyPath
                      ofObject:(id)object
                        change:(NSDictionary*)change
                       context:(void*)context
{
    (void)context;
    (void)change;
    if ([keyPath isEqualToString:@"title"])
    {
        WKWebView* webView = (WKWebView*)object;
        if (self.backend && webView.title)
        {
            auto* backendPtr = static_cast<ucf::infrastructure::webview::WkWebView*>(self.backend);
            std::string title = std::string(webView.title.UTF8String);
            backendPtr->emitTitleChanged(title);
        }
    }
}

- (void)userContentController:(WKUserContentController*)userContentController
      didReceiveScriptMessage:(WKScriptMessage*)message
{
    (void)userContentController;
    if (self.backend && message.body && [message.body isKindOfClass:[NSString class]])
    {
        auto* backendPtr = static_cast<ucf::infrastructure::webview::WkWebView*>(self.backend);
        std::string channel = std::string(message.name.UTF8String ?: "");
        std::string payload = std::string(((NSString*)message.body).UTF8String ?: "");
        backendPtr->emitScriptMessage(channel, payload);
    }
}

- (void)webView:(WKWebView*)webView startURLSchemeTask:(id<WKURLSchemeTask>)urlSchemeTask
{
    (void)webView;
    if (!self.backend)
    {
        NSError* error = [NSError errorWithDomain:@"WebViewEngine" code:500 userInfo:nil];
        [urlSchemeTask didFailWithError:error];
        return;
    }

    NSURLRequest* nsRequest = urlSchemeTask.request;
    if (!nsRequest)
    {
        NSError* error = [NSError errorWithDomain:@"WebViewEngine" code:400 userInfo:nil];
        [urlSchemeTask didFailWithError:error];
        return;
    }

    // Convert NSURLRequest to WebRequest
    std::string url = nsRequest.URL ? std::string(nsRequest.URL.absoluteString.UTF8String) : "";
    std::string method = nsRequest.HTTPMethod ? std::string(nsRequest.HTTPMethod.UTF8String) : "GET";

    ucf::infrastructure::webview::WebRequest webRequest;
    webRequest.url = url;
    webRequest.method = method;

    // Extract headers
    if (nsRequest.allHTTPHeaderFields)
    {
        for (NSString* key in nsRequest.allHTTPHeaderFields)
        {
            NSString* value = nsRequest.allHTTPHeaderFields[key];
            webRequest.headers[std::string(key.UTF8String)] = std::string(value.UTF8String ?: "");
        }
    }

    // Extract body as vector<uint8_t>
    if (nsRequest.HTTPBody)
    {
        const uint8_t* bodyPtr = static_cast<const uint8_t*>(nsRequest.HTTPBody.bytes);
        webRequest.body.assign(bodyPtr, bodyPtr + nsRequest.HTTPBody.length);
    }

    // Snapshot the interceptors on the main thread so the off-thread resolve is
    // independent of the backend's lifetime (the shared_ptrs keep the resolver
    // alive even if the WkWebView is destroyed mid-flight).
    auto* backendPtr = static_cast<ucf::infrastructure::webview::WkWebView*>(self.backend);
    auto interceptors = backendPtr->internalDispatcher().snapshot();

    // Track the task as in-flight (retains it) so we can detect a later stop.
    [self.activeTasks addObject:urlSchemeTask];

    // Blocks capture `self` strongly (this file is manual reference counting):
    // the helper stays alive through the async chain, so activeTasks stays valid.
    // The backend may still be destroyed underneath us (nulls self.backend).
    dispatch_async(resolveQueue(), ^{
        // Reads the file off the main thread.
        ucf::infrastructure::webview::InterceptResult result =
            ucf::infrastructure::webview::InterceptorDispatcher::dispatchSnapshot(interceptors, webRequest);

        dispatch_async(dispatch_get_main_queue(), ^{
            // Skip if the backend is gone or the task was stopped/torn down: a
            // stopped WKURLSchemeTask must never be messaged again.
            if (!self.backend)
            {
                return;
            }
            if (![self.activeTasks containsObject:urlSchemeTask])
            {
                return;
            }
            [self deliverResult:result toTask:urlSchemeTask];
            [self.activeTasks removeObject:urlSchemeTask];
        });
    });
}

- (void)deliverResult:(const ucf::infrastructure::webview::InterceptResult&)result
               toTask:(id<WKURLSchemeTask>)urlSchemeTask
{
    using ucf::infrastructure::webview::InterceptAction;
    switch (result.action)
    {
        case InterceptAction::Continue:
        {
            // Custom-scheme request no interceptor served. WebKit delegates the
            // full response to this handler, so Continue is unsupported -> fail.
            NSString* scheme = urlSchemeTask.request.URL.scheme ?: @"?";
            NSString* desc = [NSString stringWithFormat:@"%@:// request was not handled", scheme];
            NSError* error = [NSError errorWithDomain:@"WebViewEngine"
                                                 code:501
                                             userInfo:@{ NSLocalizedDescriptionKey: desc }];
            [urlSchemeTask didFailWithError:error];
            break;
        }
        case InterceptAction::Respond:
        {
            if (!result.response)
            {
                // Respond without a response is a programming error at the
                // interceptor level. Fail the task explicitly instead of
                // leaving it pending.
                NSError* error = [NSError errorWithDomain:@"WebViewEngine"
                                                     code:500
                                                 userInfo:@{ NSLocalizedDescriptionKey:
                                                                 @"Respond action with no response" }];
                [urlSchemeTask didFailWithError:error];
                break;
            }
            {
                const auto& response = *result.response;

                // Build headers dictionary
                NSMutableDictionary* headerDict = [NSMutableDictionary dictionary];
                for (const auto& [key, value] : response.headers)
                {
                    headerDict[[NSString stringWithUTF8String:key.c_str()]] =
                        [NSString stringWithUTF8String:value.c_str()];
                }
                if (!response.mimeType.empty())
                {
                    headerDict[@"Content-Type"] = [NSString stringWithUTF8String:response.mimeType.c_str()];
                }

                // Create response
                NSHTTPURLResponse* nsResponse = [[NSHTTPURLResponse alloc]
                    initWithURL:urlSchemeTask.request.URL
                    statusCode:response.statusCode
                    HTTPVersion:@"HTTP/1.1"
                    headerFields:headerDict
                ];

                // Send response and data
                [urlSchemeTask didReceiveResponse:nsResponse];
                if (!response.body.empty())
                {
                    NSData* bodyData = [NSData dataWithBytes:response.body.data()
                                                     length:response.body.size()];
                    [urlSchemeTask didReceiveData:bodyData];
                }
                [urlSchemeTask didFinish];
                [nsResponse release];
            }
            break;
        }
        case InterceptAction::Fail:
        {
            int errorCode = result.error ? result.error->code : 500;
            NSString* errorMsg = result.error ?
                [NSString stringWithUTF8String:result.error->message.c_str()] :
                @"Unknown error";
            NSDictionary* userInfo = @{ NSLocalizedDescriptionKey : errorMsg };
            NSError* error = [NSError errorWithDomain:@"WebViewEngine" code:errorCode userInfo:userInfo];
            [urlSchemeTask didFailWithError:error];
            break;
        }
    }
}

- (void)webView:(WKWebView*)webView stopURLSchemeTask:(id<WKURLSchemeTask>)urlSchemeTask
{
    (void)webView;
    // Mark the task dead so any in-flight resolve that completes later skips it.
    [self.activeTasks removeObject:urlSchemeTask];
}

@end

namespace ucf::infrastructure::webview {

struct WkWebView::Impl
{
    WKWebView* webView = nullptr;
    WkWebViewHelper* helper = nullptr;
    std::vector<std::string> customSchemes;
};

WkWebView::WkWebView()
    : m_impl(std::make_unique<Impl>())
{
}

WkWebView::~WkWebView()
{
    @autoreleasepool {
        // Pending WebKit blocks can retain the helper beyond the view. Invalidate
        // their backend before stopping any load or releasing either object.
        m_impl->helper.backend = nullptr;
        if (m_impl->webView)
        {
            m_impl->webView.navigationDelegate = nil;
            m_impl->webView.UIDelegate = nil;
            [m_impl->webView removeObserver:m_impl->helper forKeyPath:@"title"];
            [m_impl->webView stopLoading];
            [m_impl->webView release];
        }
        if (m_impl->helper)
        {
            m_impl->helper.activeTasks = nil;
            [m_impl->helper release];
        }
    }
}

bool WkWebView::initialize(const WebViewInitOptions& options)
{
    if (isInitialized())
    {
        return false;
    }

    // Validate, deduplicate, and default the custom schemes (shared with the Windows backend).
    std::optional<std::vector<std::string>> schemes =
        ucf::infrastructure::webview::scheme_utils::normalizeCustomSchemes(options.customSchemes);
    if (!schemes)
    {
        return false;
    }

    @autoreleasepool {
        WKWebViewConfiguration* config = [[[WKWebViewConfiguration alloc] init] autorelease];
        if (!options.userDataFolder.empty())
        {
            if (@available(macOS 14.0, *))
            {
                NSUUID* identifier = persistentDataStoreIdentifier(options.userDataFolder);
                if (!identifier)
                {
                    return false;
                }
                config.websiteDataStore = [WKWebsiteDataStore dataStoreForIdentifier:identifier];
            }
            else
            {
                return false;
            }
        }

        markInitialized();

        m_impl->helper = [[WkWebViewHelper alloc] init];
        m_impl->helper.backend = reinterpret_cast<void*>(this);
        m_impl->helper.activeTasks = [NSMutableSet set];

        WKUserContentController* ucc = [[[WKUserContentController alloc] init] autorelease];

        // Add document-start scripts
        for (const auto& script : options.documentStartScripts)
        {
            NSString* scriptStr = [NSString stringWithUTF8String:script.c_str()];
            WKUserScript* userScript = [[[WKUserScript alloc] initWithSource:scriptStr
                                                                injectionTime:WKUserScriptInjectionTimeAtDocumentStart
                                                             forMainFrameOnly:YES] autorelease];
            [ucc addUserScript:userScript];
        }

        // Register script message handlers
        for (const auto& channel : options.scriptChannels)
        {
            NSString* channelName = [NSString stringWithUTF8String:channel.c_str()];
            [ucc addScriptMessageHandler:m_impl->helper name:channelName];
        }

        config.userContentController = ucc;

        // Controls whether JavaScript may open windows without a user gesture.
        config.preferences.javaScriptCanOpenWindowsAutomatically = options.allowPopups ? YES : NO;

        // Custom scheme handlers MUST be attached to the configuration BEFORE
        // the WKWebView is constructed; changes to config after construction
        // are silently ignored by WebKit.
        m_impl->customSchemes = *schemes;
        for (const std::string& scheme : *schemes)
        {
            NSString* nsScheme = [NSString stringWithUTF8String:scheme.c_str()];
            [config setURLSchemeHandler:m_impl->helper forURLScheme:nsScheme];
        }

        m_impl->webView = [[WKWebView alloc] initWithFrame:NSZeroRect configuration:config];
        m_impl->webView.navigationDelegate = m_impl->helper;
        m_impl->webView.UIDelegate = m_impl->helper;

        // customUserAgent replaces the full User-Agent string. (applicationNameForUserAgent
        // would only append the app name to the default UA, which is not an override.)
        if (options.userAgentOverride.has_value() && !options.userAgentOverride->empty())
        {
            NSString* ua = [NSString stringWithUTF8String:options.userAgentOverride->c_str()];
            m_impl->webView.customUserAgent = ua;
        }

        // Observe title changes
        [m_impl->webView addObserver:m_impl->helper
                          forKeyPath:@"title"
                             options:NSKeyValueObservingOptionNew
                             context:nullptr];

        // Build the network access-control rules (if any). When a policy is
        // present we DEFER readiness until the rules are compiled and installed,
        // so the very first navigation is already governed by them (fail-closed).
        std::string ruleJson;
        if (options.networkPolicy.has_value())
        {
            ruleJson = content_policy::buildContentRuleListJson(*options.networkPolicy);
        }

        // The block retains the helper; the destructor nulls helper.backend
        // before releasing it, so a destroyed backend is detected and skipped.
        WkWebViewHelper* helper = m_impl->helper;

        if (ruleJson.empty())
        {
            setReady(true);

            // Notify readiness on the next main-loop turn so late-registered
            // callbacks still receive it (matches async backends like WebView2).
            dispatch_async(dispatch_get_main_queue(), ^{
                if (helper.backend)
                {
                    auto* backendPtr = static_cast<ucf::infrastructure::webview::WkWebView*>(helper.backend);
                    backendPtr->emitWebViewReady();
                }
            });
        }
        else
        {
            // Fail-closed: stay not-ready until the rule list is installed.
            const std::string ruleId = stableRuleIdentifier(ruleJson);
            NSString* identifier = [NSString stringWithUTF8String:ruleId.c_str()];
            NSString* encoded = [NSString stringWithUTF8String:ruleJson.c_str()];
            WKContentRuleListStore* store = [WKContentRuleListStore defaultStore];
            WKUserContentController* uccRef = ucc;

            void (^installAndReady)(WKContentRuleList*) = ^(WKContentRuleList* list) {
                if (!helper.backend) { return; }
                [uccRef addContentRuleList:list];
                auto* backendPtr = static_cast<ucf::infrastructure::webview::WkWebView*>(helper.backend);
                backendPtr->markReady();
            };

            // Reuse a previously compiled list when the policy is unchanged;
            // otherwise compile it. Both callbacks are delivered on the main thread.
            [store lookUpContentRuleListForIdentifier:identifier
                                    completionHandler:^(WKContentRuleList* found, NSError* lookupError) {
                (void)lookupError;
                if (!helper.backend) { return; }
                if (found)
                {
                    installAndReady(found);
                    return;
                }
                [store compileContentRuleListForIdentifier:identifier
                                    encodedContentRuleList:encoded
                                         completionHandler:^(WKContentRuleList* compiled, NSError* compileError) {
                    if (compiled)
                    {
                        installAndReady(compiled);
                    }
                    else if (helper.backend)
                    {
                        auto* backendPtr = static_cast<ucf::infrastructure::webview::WkWebView*>(helper.backend);
                        const char* desc = compileError.localizedDescription.UTF8String;
                        std::string msg = desc ? std::string(desc) : std::string("content rule list compilation failed");
                        backendPtr->emitLoadFailed(kWebErrorContentPolicyCompileFailed, msg);
                    }
                }];
            }];
        }
    }

    return true;
}

void WkWebView::loadUrl(const std::string& url)
{
    if (!m_impl->webView || url.empty())
    {
        return;
    }

    @autoreleasepool {
        NSString* urlStr = [NSString stringWithUTF8String:url.c_str()];
        NSURL* nsUrl = [NSURL URLWithString:urlStr];
        if (nsUrl)
        {
            NSURLRequest* request = [NSURLRequest requestWithURL:nsUrl];
            [m_impl->webView loadRequest:request];
        }
    }
}

void WkWebView::reload()
{
    if (m_impl->webView)
    {
        [m_impl->webView reload];
    }
}

void WkWebView::stop()
{
    if (m_impl->webView)
    {
        [m_impl->webView stopLoading];
    }
}

void WkWebView::evaluateJavaScript(const std::string& js, JavaScriptResultCallback callback)
{
    if (!m_impl->webView || js.empty())
    {
        if (callback)
        {
            callback(false, "", WebError{ -1, "web view not ready or empty script" });
        }
        return;
    }

    @autoreleasepool {
        NSString* jsStr = [NSString stringWithUTF8String:js.c_str()];
        if (!callback)
        {
            [m_impl->webView evaluateJavaScript:jsStr completionHandler:nil];
            return;
        }
        // The block copies the std::function by value (block copy invokes the
        // C++ copy constructor), so the callback outlives this scope.
        WkWebViewHelper* helper = m_impl->helper;
        [m_impl->webView evaluateJavaScript:jsStr completionHandler:^(id result, NSError* error) {
            if (!helper.backend)
            {
                return;
            }
            if (error)
            {
                callback(false, "",
                         WebError{ static_cast<int>(error.code),
                                   std::string(error.localizedDescription.UTF8String ?: "") });
                return;
            }
            callback(true, jsonStringFromJSResult(result), WebError{});
        }];
    }
}

NativeHostHandle WkWebView::nativeHostHandle() const
{
    return reinterpret_cast<NativeHostHandle>(m_impl->webView);
}

} // namespace ucf::infrastructure::webview

#else

// Stub for non-macOS platforms (should use WebView2 on Windows, Stub elsewhere)
namespace ucf::infrastructure::webview {

WkWebView::WkWebView() : m_impl(std::make_unique<Impl>()) {}
WkWebView::~WkWebView() = default;
bool WkWebView::initialize(const WebViewInitOptions&) { return false; }
void WkWebView::loadUrl(const std::string&) {}
void WkWebView::reload() {}
void WkWebView::stop() {}
void WkWebView::evaluateJavaScript(const std::string&, JavaScriptResultCallback) {}
NativeHostHandle WkWebView::nativeHostHandle() const { return 0; }

} // namespace ucf::infrastructure::webview

#endif
