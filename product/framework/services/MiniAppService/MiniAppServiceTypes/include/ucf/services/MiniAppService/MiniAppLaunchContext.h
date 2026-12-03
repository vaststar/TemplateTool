#pragma once

#include <string>
#include <vector>

namespace ucf::service {

struct MiniAppLaunchContext
{
    std::string appId;
    std::string appName;
    std::string entry;
    std::string packageDir;
    std::string webViewDataFolder;
    std::vector<std::string> permissions;
    std::string sessionId;
    std::string hostAppVersion;
    std::string platform;
};

} // namespace ucf::service
