#include "NetworkCaBundle.h"

#include <algorithm>
#include <fstream>
#include <memory>

#include <openssl/err.h>
#include <openssl/pem.h>
#include <openssl/x509v3.h>

#include "NetworkServiceLogger.h"

namespace ucf::service::network {
namespace {

bool isCertificateFile(const std::filesystem::path& path)
{
    auto extension = path.extension().u8string();
    std::transform(extension.begin(), extension.end(), extension.begin(), [](char8_t ch) {
        return ch >= u8'A' && ch <= u8'Z' ? static_cast<char8_t>(ch + (u8'a' - u8'A')) : ch;
    });
    return extension == u8".pem" || extension == u8".crt" || extension == u8".cer";
}

std::string readCaCertificates(const std::filesystem::path& path)
{
    constexpr std::streamoff maxFileSize = 1024 * 1024;
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    const std::streamoff size = input.tellg();
    if (size <= 0 || size > maxFileSize)
    {
        return {};
    }

    std::string contents(static_cast<std::size_t>(size), '\0');
    if (!input.seekg(0) || !input.read(contents.data(), size)
        || contents.find("PRIVATE KEY-----") != std::string::npos)
    {
        return {};
    }

    using Bio = std::unique_ptr<BIO, decltype(&BIO_free)>;
    const Bio source(BIO_new_mem_buf(contents.data(), static_cast<int>(contents.size())), &BIO_free);
    const Bio output(BIO_new(BIO_s_mem()), &BIO_free);
    if (!source || !output)
    {
        return {};
    }

    const auto freeEntries = [](STACK_OF(X509_INFO)* entries) {
        sk_X509_INFO_pop_free(entries, X509_INFO_free);
    };
    const auto rejectPassword = [](char*, int, int, void*) -> int { return 0; };
    const std::unique_ptr<STACK_OF(X509_INFO), decltype(freeEntries)> entries(
        PEM_X509_INFO_read_bio(source.get(), nullptr, rejectPassword, nullptr), freeEntries);
    if (!entries)
    {
        ERR_clear_error();
        return {};
    }

    for (int index = 0; index < sk_X509_INFO_num(entries.get()); ++index)
    {
        const auto* entry = sk_X509_INFO_value(entries.get(), index);
        if (!entry->x509 || entry->x_pkey || entry->crl || X509_check_ca(entry->x509) <= 0)
        {
            return {};
        }
        if (PEM_write_bio_X509(output.get(), entry->x509) != 1)
        {
            ERR_clear_error();
            return {};
        }
    }

    char* pem = nullptr;
    const auto length = BIO_get_mem_data(output.get(), &pem);
    return length > 0 ? std::string(pem, static_cast<std::size_t>(length)) : std::string{};
}

}

std::string readAdditionalCaBundle(const std::filesystem::path& directory)
{
    std::error_code error;
    if (!std::filesystem::exists(directory, error) && !error)
    {
        return {};
    }

    std::string bundle;
    const std::filesystem::directory_iterator end;
    std::filesystem::directory_iterator entry(directory, error);
    for (; !error && entry != end; entry.increment(error))
    {
        const auto& path = entry->path();
        std::error_code entryError;
        if (!isCertificateFile(path) || !entry->is_regular_file(entryError))
        {
            continue;
        }

        const auto pem = readCaCertificates(path);
        if (pem.empty())
        {
            SERVICE_LOG_WARN("Ignoring an unreadable or invalid CA file: " << path.filename());
            continue;
        }
        bundle += pem;
    }

    if (error)
    {
        SERVICE_LOG_WARN("Cannot read additional CA directory: " << directory
                         << ", error: " << error.message());
        return {};
    }
    if (!bundle.empty())
    {
        SERVICE_LOG_INFO("Loaded additional CA certificates from " << directory);
    }
    return bundle;
}

}
