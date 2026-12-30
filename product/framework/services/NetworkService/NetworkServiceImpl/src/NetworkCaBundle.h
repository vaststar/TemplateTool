#pragma once

#include <filesystem>
#include <string>

namespace ucf::service::network {

[[nodiscard]] std::string readAdditionalCaBundle(const std::filesystem::path& directory);

}
