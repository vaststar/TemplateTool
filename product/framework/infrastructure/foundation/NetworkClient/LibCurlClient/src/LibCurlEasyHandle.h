#pragma once

#include <atomic>
#include <map>
#include <memory>
#include <string_view>
#include <curl/curl.h>
#include <ucf/infrastructure/NetworkClient/NetworkModelTypes/http/NetworkHttpTypes.h>
namespace ucf::infrastructure::network::libcurl{
class LibCurlEasyHandle final
{
public:
    LibCurlEasyHandle(ucf::infrastructure::network::http::HttpHeaderCallback headerCallback, ucf::infrastructure::network::http::HttpBodyCallback bodyCallback, ucf::infrastructure::network::http::HttpCompletionCallback completionCallback);
    ~LibCurlEasyHandle();
    LibCurlEasyHandle(const LibCurlEasyHandle&) = delete;
    LibCurlEasyHandle(LibCurlEasyHandle&&) = delete;
    LibCurlEasyHandle& operator=(const LibCurlEasyHandle&) = delete;
    LibCurlEasyHandle& operator=(LibCurlEasyHandle&&) = delete;
public:
    void setHttpMethod(ucf::infrastructure::network::http::HTTPMethod method);
    void setURI(const std::string& uri);
    void setHeaders(const ucf::infrastructure::network::http::NetworkHttpHeaders& headers);
    void setTrackingId(const std::string& trackingId);
    void setRequestId(const std::string& requestId);
    std::string getRequestId() const;
    void setTimeout(int timeoutSecs);
    void setInFileSizeLarge(size_t file_size);
    CURLcode setCommonOptions();
    CURLcode setTlsTrust(std::string_view caBundlePem);
    void enableCURLDebugPrint();
    void setRequestDataString(const std::string& jsonString);
    void setRequestDataBuffer(ucf::infrastructure::network::http::ByteBufferPtr buffer, ucf::infrastructure::network::http::UploadProgressFunction progressFunc);
    void setRequestDataFile(const std::string& filePath, ucf::infrastructure::network::http::UploadProgressFunction progressFunc);

public:
    size_t readRequestBody(char *data, size_t size);
    int seekRequestBody(curl_off_t offset, int origin);

    void clearResponseHeaders() noexcept;
    void addResponseHeader(const std::string& key, const std::string& val);
    void headersCompleted();
    void appendResponseBody(char *data, size_t size);
    void finishHandle(CURLcode code) noexcept;
    // Internal C callback bridge; called only from a catch block.
    void recordCallbackFailure(const char* phase) noexcept;
public:
    CURL* getHandle() const;
private:
    ucf::infrastructure::network::http::ResponseErrorStruct makeErrorData(CURLcode code);
private:
    class DataPrivate;
    std::unique_ptr<DataPrivate> mDataPrivate;
    std::atomic_bool mFinished{false};
};
}
