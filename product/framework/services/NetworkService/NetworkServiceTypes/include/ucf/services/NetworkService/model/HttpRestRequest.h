#pragma once

#include <string>
#include <memory>
#include <vector>

#include <ucf/services/NetworkService/NetworkServiceTypesExport.h>
#include <ucf/services/NetworkService/model/HttpDeclareTypes.h>

namespace ucf::service::network::http{
class NETWORK_SERVICE_TYPES_API HttpRestRequest final
{
public:
    HttpRestRequest();
    HttpRestRequest(const HTTPMethod& requestMethod, const std::string& uri, const NetworkHttpHeaders& headers, const std::string& body, int timeoutSecs);
    HttpRestRequest(const HttpRestRequest&) = delete;
    HttpRestRequest(HttpRestRequest&&) = delete;
    HttpRestRequest& operator=(const HttpRestRequest&) = delete;
    HttpRestRequest& operator=(HttpRestRequest&&) = delete;
    ~HttpRestRequest();

    const std::string& getRequestId() const;
    const std::string& getTrackingId() const;
    HTTPMethod getRequestMethod() const;
    const std::string& getRequestUri() const;
    const NetworkHttpHeaders& getRequestHeaders() const;
    int getTimeout() const;

    // When disabled, the REST callback receives the original redirect response.
    void setFollowRedirects(bool followRedirects);
    bool getFollowRedirects() const;

    // An empty bundle selects the standard platform trust configuration.
    void setCaBundlePem(std::string pem);
    const std::string& getCaBundlePem() const;

    size_t getPayloadSize() const;
    const std::string& getPayloadJsonString() const;
private:
    class DataPrivate;
    std::unique_ptr<DataPrivate> mDataPrivate;
};
}
