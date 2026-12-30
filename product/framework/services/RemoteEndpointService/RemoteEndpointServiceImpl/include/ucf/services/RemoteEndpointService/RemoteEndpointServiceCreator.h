#pragma once

#include <memory>

#include <ucf/services/RemoteEndpointService/RemoteEndpointServiceImplExport.h>

namespace ucf::service {
class IRemoteEndpointService;
}

namespace ucf::service::impl {

REMOTE_ENDPOINT_SERVICE_IMPL_API std::shared_ptr<IRemoteEndpointService> createRemoteEndpointService();

}
