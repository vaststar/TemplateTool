#pragma once

#include <string>

#include <ucf/agents/MiniAppRuntimeAgent/IBridgeMethodHandler.h>

namespace commonHead::viewModels {

// Built-in "system" bridge module (no permissions). The runtime view model
// supplies the service's launch details at construction time.
//   system.getInfo -> { platform, appId, appName, appVersion, sdkVersion }
class SystemBridgeHandler : public ucf::agents::IBridgeMethodHandler
{
public:
    struct Info
    {
        std::string appId;
        std::string appName;
        std::string appVersion;
        std::string platform;
    };

    explicit SystemBridgeHandler(Info info);

    [[nodiscard]] std::string moduleName() const override;
    void handle(const std::string& action,
                const ucf::agents::JsonValue& params,
                Reply reply) override;

private:
    Info mInfo;
};
} // namespace commonHead::viewModels
