#pragma once

#include <ucf/services/RemoteEndpointService/IRemoteEndpointService.h>

#include "RemoteEndpointManager.h"

namespace ucf::service {

class RemoteEndpointService final : public IRemoteEndpointService
{
public:
    [[nodiscard]] std::string getServiceName() const override;
    [[nodiscard]] RemoteServiceEndpointResult getEndpoint(RemoteServiceKind service) const override;

protected:
    void initService() override;
    void deinitService() override;

private:
    RemoteEndpointManager mManager;
};

}
