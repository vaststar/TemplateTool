#pragma once

#include <functional>
#include <string>
#include <ucf/infrastructure/NetworkClient/NetworkModelTypes/http/NetworkHttpTypes.h>

namespace ucf::infrastructure::network::http{
class NetworkHttpRequest;
}

namespace ucf::service::network::http{
class INetworkHttpHandler
{
public:
    INetworkHttpHandler() = default;
    INetworkHttpHandler(const INetworkHttpHandler&) = delete;
    INetworkHttpHandler(INetworkHttpHandler&&) = delete;
    INetworkHttpHandler& operator=(const INetworkHttpHandler&) = delete;
    INetworkHttpHandler& operator=(INetworkHttpHandler&&) = delete;
    virtual ~INetworkHttpHandler() = default;
public:
    virtual const ucf::infrastructure::network::http::NetworkHttpRequest& getHttpRequest() const = 0;
    virtual void setCaBundlePem(std::string pem) = 0;
    virtual void setResponseHeader(int statusCode, const ucf::infrastructure::network::http::NetworkHttpHeaders& headers, std::optional<ucf::infrastructure::network::http::ResponseErrorStruct> errorData) = 0;
    virtual void appendResponseBody(const ucf::infrastructure::network::http::ByteBuffer& buffer, bool isFinished) = 0;
    virtual void completeResponse(const ucf::infrastructure::network::http::HttpResponseMetrics& metrics) = 0;
    
    virtual bool tryPrepareRedirectRequest() {return false;}

    virtual bool shouldRetryRequest() const {return false;}
    virtual int getRetryAfterMillSecs() const {return 1;}
    virtual void prepareRetryRequest() {}


};
}