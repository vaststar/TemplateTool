#pragma once

#include <string_view>

#include <curl/curl.h>

#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif

#if defined(__linux__) && !defined(__ANDROID__)
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#endif

namespace ucf::infrastructure::network::libcurl {

inline CURLcode setCaBundle(CURL* handle, std::string_view pem)
{
    curl_blob caBundle{const_cast<char*>(pem.data()), pem.size(), CURL_BLOB_COPY};
    return curl_easy_setopt(handle, CURLOPT_CAINFO_BLOB, &caBundle);
}

inline CURLcode configureTlsTrust(CURL* handle, std::string_view additionalCa)
{
#if defined(_WIN32)
    // OpenSSL can use the Windows stores together with the additional PEM.
    if (const auto result = curl_easy_setopt(handle, CURLOPT_SSL_OPTIONS, CURLSSLOPT_NATIVE_CA);
        result != CURLE_OK)
    {
        return result;
    }
    if (const auto result = curl_easy_setopt(handle, CURLOPT_PROXY_SSL_OPTIONS, CURLSSLOPT_NATIVE_CA);
        result != CURLE_OK)
    {
        return result;
    }
#elif defined(__APPLE__) && TARGET_OS_OSX
    // The macOS build enables SecTrust. Explicitly keep it enabled when
    // adding a CA bundle, which otherwise selects file-based trust only.
    if (!additionalCa.empty())
    {
        if (const auto result = curl_easy_setopt(handle, CURLOPT_SSL_OPTIONS, CURLSSLOPT_NATIVE_CA);
            result != CURLE_OK)
        {
            return result;
        }
    }
#elif defined(__linux__) && !defined(__ANDROID__)
    char* defaultBundle = nullptr;
    if (const auto result = curl_easy_getinfo(handle, CURLINFO_CAINFO, &defaultBundle);
        result != CURLE_OK)
    {
        return result;
    }

    std::error_code error;
    constexpr auto fedoraBundle = "/etc/pki/ca-trust/extracted/pem/tls-ca-bundle.pem";
    const bool hasDefaultBundle = defaultBundle && std::filesystem::is_regular_file(defaultBundle, error);
    const char* systemBundle = hasDefaultBundle ? defaultBundle : nullptr;
    if (!systemBundle && std::filesystem::is_regular_file(fedoraBundle, error))
    {
        systemBundle = fedoraBundle;
        if (const auto result = curl_easy_setopt(handle, CURLOPT_CAINFO, systemBundle);
            result != CURLE_OK)
        {
            return result;
        }
        if (const auto result = curl_easy_setopt(handle, CURLOPT_PROXY_CAINFO, systemBundle);
            result != CURLE_OK)
        {
            return result;
        }
    }

    if (systemBundle && !additionalCa.empty())
    {
        // CAINFO_BLOB replaces CAINFO. Keep the host bundle in that blob;
        // libcurl's default CAPATH, if present, is still consulted.
        std::ifstream input(systemBundle, std::ios::binary);
        if (!input)
        {
            return CURLE_SSL_CACERT_BADFILE;
        }
        std::string merged((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
        if (input.bad() || merged.empty())
        {
            return CURLE_SSL_CACERT_BADFILE;
        }
        merged.push_back('\n');
        merged.append(additionalCa);
        return setCaBundle(handle, merged);
    }
#endif
    return additionalCa.empty() ? CURLE_OK : setCaBundle(handle, additionalCa);
}

}
