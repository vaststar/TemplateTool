#pragma once

#include <optional>
#include <string>
#include <string_view>

#include <ucf/utilities/UrlUtils/UrlUtilsExport.h>

namespace ucf::utilities {

class URL_UTILS_API UrlUtils final
{
public:
    // Checks the shape of an HTTPS origin and normalizes host case, port, and root slash.
    // The HTTP client handles full host parsing, resolution, and TLS at request time.
    [[nodiscard]] static std::optional<std::string> normalizeHttpsOrigin(std::string_view address);
};

}
