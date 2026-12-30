#pragma once

#include <ucf/services/RemoteEndpointService/RemoteEndpointTypes.h>
#include <ucf/services/ServiceDeclaration/IService.h>

namespace ucf::service {

class IRemoteEndpointService : public IService
{
public:
    ~IRemoteEndpointService() override = default;

    // Returns the address and trust configuration together.
    [[nodiscard]] virtual RemoteServiceEndpointResult getEndpoint(RemoteServiceKind service) const = 0;
};

}
