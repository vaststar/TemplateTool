#pragma once

#include <mutex>

#include <ucf/services/RemoteEndpointService/RemoteEndpointTypes.h>

namespace ucf::service {

class RemoteEndpointManager final
{
public:
    void loadConfiguration();
    void clearConfiguration();
    [[nodiscard]] RemoteServiceEndpointResult getEndpoint(RemoteServiceKind service) const;

private:
    using GatewayResult = std::variant<std::string, RemoteEndpointError>;

    [[nodiscard]] static GatewayResult readGatewayConfiguration();

    mutable std::mutex mMutex;
    GatewayResult mGateway = RemoteEndpointError::NotConfigured;
};

}
