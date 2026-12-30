#pragma once

#include <string>
#include <variant>

namespace ucf::service {

enum class RemoteServiceKind
{
    Auth,
    User,
    Conversation,
    File
};

struct RemoteServiceEndpoint
{
    std::string origin;
    std::string baseUrl;
};

enum class RemoteEndpointError
{
    NotConfigured,
    InvalidOrigin,
    UnknownService
};

using RemoteServiceEndpointResult = std::variant<RemoteServiceEndpoint, RemoteEndpointError>;

}
