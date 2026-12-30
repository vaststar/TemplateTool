#include <ucf/utilities/UrlUtils/UrlUtils.h>

#include <algorithm>
#include <charconv>
#include <cstdint>

namespace ucf::utilities {

std::optional<std::string> UrlUtils::normalizeHttpsOrigin(std::string_view address)
{
    std::string origin(address);
    std::transform(origin.begin(), origin.end(), origin.begin(), [](char ch) {
        return ch >= 'A' && ch <= 'Z' ? static_cast<char>(ch + ('a' - 'A')) : ch;
    });
    if (origin.ends_with('/'))
    {
        origin.pop_back();
    }

    constexpr std::string_view scheme = "https://";
    if (!origin.starts_with(scheme))
    {
        return std::nullopt;
    }
    const auto authority = std::string_view(origin).substr(scheme.size());
    if (authority.empty() || authority.find_first_of("/?#@%\\") != std::string_view::npos ||
        std::any_of(authority.begin(), authority.end(), [](unsigned char ch) { return ch <= 0x20 || ch == 0x7f; }))
    {
        return std::nullopt;
    }

    const bool bracketed = authority.starts_with('[');
    const auto separator = authority.find(bracketed ? ']' : ':');
    if (bracketed && separator == std::string_view::npos)
    {
        return std::nullopt;
    }
    const auto host = authority.substr(0, bracketed ? separator + 1 : separator);
    if (host.empty() || (bracketed ? host.find(':') == std::string_view::npos
                                  : host.find_first_of("[]") != std::string_view::npos))
    {
        return std::nullopt;
    }

    const auto suffix = authority.substr(host.size());
    if (suffix.empty())
    {
        return origin;
    }
    std::uint16_t port = 0;
    const auto* end = suffix.data() + suffix.size();
    const auto [parsed, error] = std::from_chars(suffix.data() + 1, end, port);
    if (!suffix.starts_with(':') || error != std::errc{} || parsed != end || port == 0)
    {
        return std::nullopt;
    }

    origin.resize(scheme.size() + host.size());
    if (port != 443)
    {
        origin += ":" + std::to_string(port);
    }
    return origin;
}

}
