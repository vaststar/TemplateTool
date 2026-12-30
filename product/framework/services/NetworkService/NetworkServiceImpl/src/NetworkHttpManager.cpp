#include "NetworkHttpManager.h"

#include <mutex>
#include <utility>

#include <ucf/infrastructure/NetworkClient/LibCurlClient/LibCurlClient.h>
#include <ucf/infrastructure/NetworkClient/NetworkModelTypes/http/NetworkHttpTypes.h>
#include <ucf/infrastructure/NetworkClient/NetworkModelTypes/http/NetworkHttpRequest.h>
#include <ucf/infrastructure/NetworkClient/NetworkModelTypes/http/NetworkHttpResponse.h>

#include <ucf/services/NetworkService/model/HttpDeclareTypes.h>

#include "NetworkHttpHandler/NetworkHttpRestHandler.h"
#include "NetworkHttpHandler/NetworkHttpRawHandler.h"
#include "NetworkHttpHandler/NetworkHttpDownloadToMemoryHandler.h"
#include "NetworkHttpHandler/NetworkHttpDownloadToFileHandler.h"

#include "NetworkServiceLogger.h"

#ifndef RETURN_FROM_LAMBDA_IF_DEAD
#define RETURN_FROM_LAMBDA_IF_DEAD(x) \
    auto sharedThis = x.lock();       \
    if (!sharedThis)                  \
        return;
#endif
namespace ucf::service::network::http{
/////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////
////////////////////Start DataPrivate Logic//////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////
class NetworkHttpManager::DataPrivate
{
public:
    DataPrivate();
    void setAdditionalCaBundle(std::string pem);
    std::string getAdditionalCaBundle() const;
    std::shared_ptr<ucf::infrastructure::network::http::INetworkHttpClient> getNetworkHttpClient() const;
private:
    std::shared_ptr<ucf::infrastructure::network::http::INetworkHttpClient> mNetworkHttpClient;
    mutable std::mutex mCaBundleMutex;
    std::string mAdditionalCaBundle;
};

NetworkHttpManager::DataPrivate::DataPrivate()
    :mNetworkHttpClient(std::make_shared<ucf::infrastructure::network::libcurl::LibCurlClient>())
{

}

void NetworkHttpManager::DataPrivate::setAdditionalCaBundle(std::string pem)
{
    const std::lock_guard lock(mCaBundleMutex);
    mAdditionalCaBundle = std::move(pem);
}

std::string NetworkHttpManager::DataPrivate::getAdditionalCaBundle() const
{
    const std::lock_guard lock(mCaBundleMutex);
    return mAdditionalCaBundle;
}

std::shared_ptr<ucf::infrastructure::network::http::INetworkHttpClient> NetworkHttpManager::DataPrivate::getNetworkHttpClient() const
{
    return mNetworkHttpClient;
}
/////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////
////////////////////Finish DataPrivate Logic//////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////

/////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////
////////////////////Start NetworkHttpManager Logic///////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////
NetworkHttpManager::NetworkHttpManager()
    : mDataPrivate(std::make_unique<DataPrivate>())
{
    SERVICE_LOG_DEBUG("NetworkHttpManager constructed, address: " << this);
}

NetworkHttpManager::~NetworkHttpManager()
{
    SERVICE_LOG_DEBUG("NetworkHttpManager destroying, address: " << this);
}

void NetworkHttpManager::setAdditionalCaBundle(std::string pem)
{
    mDataPrivate->setAdditionalCaBundle(std::move(pem));
}

void NetworkHttpManager::sendHttpRestRequest(const ucf::service::network::http::HttpRestRequest& restRequest, const HttpRestResponseCallbackFunc& restResponseCallback, const std::source_location location)
{
    auto httpHandler = std::make_shared<NetworkHttpRestHandler>(restRequest, restResponseCallback);
    sendHttpRequest(httpHandler, location);
}

void NetworkHttpManager::sendHttpRawRequest(const ucf::service::network::http::HttpRawRequest& rawRequest, const ucf::service::network::http::HttpRawResponseCallbackFunc& rawResponseCallback, const std::source_location location)
{
    auto httpHandler = std::make_shared<NetworkHttpRawHandler>(rawRequest, rawResponseCallback);
    sendHttpRequest(httpHandler, location);
}

void NetworkHttpManager::downloadContentToMemory(const ucf::service::network::http::HttpDownloadToMemoryRequest& downloadRequest, const ucf::service::network::http::HttpDownloadToMemoryResponseCallbackFunc& downloadResponseCallback, const std::source_location location)
{
    auto httpHandler = std::make_shared<NetworkHttpDownloadToMemoryHandler>(downloadRequest, downloadResponseCallback);
    sendHttpRequest(httpHandler, location);
}

void NetworkHttpManager::downloadContentToFile(const ucf::service::network::http::HttpDownloadToFileRequest& downloadRequest, const ucf::service::network::http::HttpDownloadToFileResponseCallbackFunc& downloadResponseCallback, const std::source_location location)
{
    auto httpHandler = std::make_shared<NetworkHttpDownloadToFileHandler>(downloadRequest, downloadResponseCallback);
    sendHttpRequest(httpHandler, location);
}

void NetworkHttpManager::cancelRequest(const std::string& requestId)
{
    mDataPrivate->getNetworkHttpClient()->cancelRequest(requestId);
}

void NetworkHttpManager::sendHttpRequest(std::shared_ptr<INetworkHttpHandler> httpHandler, const std::source_location location)
{
   SERVICE_LOG_DEBUG("about making http request:" << httpHandler->getHttpRequest().toString() <<", from: "
              << location.file_name() << '('
              << location.line() << ':'
              << location.column() << ") `"
              << location.function_name());

//     using json = nlohmann::json;
//     // parse explicitly
//     auto j = json::parse(R"({"happy": true, "pi": 3.141})");
//     // explicit conversion to string
// std::string s = j.dump();    // {"happy":true,"pi":3.141}
//     SERVICE_LOG_DEBUG("test:" << s);

    std::string trackingId = httpHandler->getHttpRequest().getTrackingId();
    std::string requestId = httpHandler->getHttpRequest().getRequestId();
    auto curlHeaderCallback = [httpHandler, requestId, trackingId, this, weakThis = weak_from_this()](int statusCode, const ucf::infrastructure::network::http::NetworkHttpHeaders& headers, std::optional<ucf::infrastructure::network::http::ResponseErrorStruct> errorData) {
        RETURN_FROM_LAMBDA_IF_DEAD(weakThis);
        SERVICE_LOG_DEBUG("receive header, status code: " << statusCode << ", requestId: " << requestId << ", trackingId: " << trackingId);
        httpHandler->setResponseHeader(statusCode, headers, errorData);
    };

    auto curlBodyCallback = [httpHandler, requestId, trackingId, this, weakThis = weak_from_this()](const ucf::infrastructure::network::http::ByteBuffer& buffer, bool isFinished){
        RETURN_FROM_LAMBDA_IF_DEAD(weakThis);
        SERVICE_LOG_DEBUG("receive body data, size: " << buffer.size() << ", isFinished: "<< isFinished<< ", requestId: "<< requestId<< ", trackingId: " << trackingId);
        httpHandler->appendResponseBody(buffer, isFinished);
    };

    auto curlCompletionCallback = [httpHandler, requestId, trackingId, this, weakThis = weak_from_this()](const ucf::infrastructure::network::http::HttpResponseMetrics& metrics){
        RETURN_FROM_LAMBDA_IF_DEAD(weakThis);
        SERVICE_LOG_DEBUG("receive completion callback"<< ", requestId: "<< requestId<< ", trackingId: "<< trackingId);
        if (httpHandler->tryPrepareRedirectRequest())
        {
            SERVICE_LOG_DEBUG("will redirect "<< ", requestId: "<< requestId<< ", trackingId: "<< trackingId);
            sendHttpRequest(httpHandler);
        }
        else if (httpHandler->shouldRetryRequest())
        {
            SERVICE_LOG_DEBUG("will retry after" << httpHandler->getRetryAfterMillSecs()<< "ms, requestId: "<< requestId<< ", trackingId: "<< trackingId);
            httpHandler->prepareRetryRequest();
            sendHttpRequest(httpHandler);
        }
        else
        {
            httpHandler->completeResponse(metrics);
        }
    };
    httpHandler->setCaBundlePem(mDataPrivate->getAdditionalCaBundle());
    mDataPrivate->getNetworkHttpClient()->makeGenericRequest(httpHandler->getHttpRequest(), curlHeaderCallback, curlBodyCallback, curlCompletionCallback);
}
/////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////
////////////////////Finish NetworkHttpManager Logic///////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////
}
