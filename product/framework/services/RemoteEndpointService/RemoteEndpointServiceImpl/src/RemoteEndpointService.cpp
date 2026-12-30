#include "RemoteEndpointService.h"

#include <ucf/services/RemoteEndpointService/RemoteEndpointServiceCreator.h>

namespace ucf::service {

std::string RemoteEndpointService::getServiceName() const
{
    return "RemoteEndpointService";
}

RemoteServiceEndpointResult RemoteEndpointService::getEndpoint(RemoteServiceKind service) const
{
    return mManager.getEndpoint(service);
}

void RemoteEndpointService::initService()
{
    mManager.loadConfiguration();
}

void RemoteEndpointService::deinitService()
{
    mManager.clearConfiguration();
}

namespace impl {

std::shared_ptr<IRemoteEndpointService> createRemoteEndpointService()
{
    return std::make_shared<RemoteEndpointService>();
}

}
}
