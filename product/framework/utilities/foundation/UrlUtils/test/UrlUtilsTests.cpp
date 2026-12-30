#include <optional>
#include <string>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <ucf/utilities/UrlUtils/UrlUtils.h>

TEST_CASE("UrlUtils normalizes configured HTTPS origins", "[UrlUtils]")
{
    const auto [address, expected] = GENERATE(table<const char*, const char*>({
        {"HTTPS://EXAMPLE.INVALID:443/", "https://example.invalid"},
        {"https://localhost:8443/", "https://localhost:8443"},
        {"https://[::1]:8443/", "https://[::1]:8443"},
        {"https://example.invalid:00443/", "https://example.invalid"},
        {"http://example.invalid", nullptr},
        {"https://user:pass@example.invalid", nullptr},
        {"https://example.invalid/api", nullptr},
        {"https://example.invalid/../", nullptr},
        {"https://example.invalid/?", nullptr},
        {"https://example.invalid/#", nullptr},
        {"https://example.invalid:0", nullptr},
        {"https://:8443", nullptr},
        {"https://example.invalid:invalid", nullptr},
        {"https://example.invalid:65536", nullptr},
        {"https://[::1", nullptr},
        {"https://[::1]extra", nullptr},
        {"https://example.invalid%2fother", nullptr},
        {"https:///example.invalid", nullptr}
    }));
    CAPTURE(address);
    const auto actual = ucf::utilities::UrlUtils::normalizeHttpsOrigin(address);
    const auto expectedOrigin = expected ? std::optional<std::string>(expected) : std::nullopt;
    CHECK(actual == expectedOrigin);
}
