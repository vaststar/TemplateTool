#include "RemoteEndpointManager.h"

#include <cstdlib>
#include <optional>
#include <string_view>
#include <utility>

#include <ucf/utilities/UrlUtils/UrlUtils.h>

namespace ucf::service {
namespace {

using Error = RemoteEndpointError;

std::optional<std::string_view> pathForService(RemoteServiceKind service)
{
    switch (service)
    {
    case RemoteServiceKind::Auth: return "/api/auth";
    case RemoteServiceKind::User: return "/api/users";
    case RemoteServiceKind::Conversation: return "/api/conversations";
    case RemoteServiceKind::File: return "/api/files";
    }
    return std::nullopt;
}

}

RemoteEndpointManager::GatewayResult RemoteEndpointManager::readGatewayConfiguration()
{
    constexpr std::string_view defaultOrigin = "https://localhost:8443";
    const auto* value = std::getenv("TEMPLATETOOL_SERVER_URL");
    const auto configuredOrigin = value && *value ? std::string_view(value) : defaultOrigin;
    auto origin = utilities::UrlUtils::normalizeHttpsOrigin(configuredOrigin);
    if (!origin)
    {
        return Error::InvalidOrigin;
    }

    return std::move(*origin);
}

void RemoteEndpointManager::loadConfiguration()
{
    auto gateway = readGatewayConfiguration();
    const std::lock_guard lock(mMutex);
    mGateway = std::move(gateway);
}

void RemoteEndpointManager::clearConfiguration()
{
    const std::lock_guard lock(mMutex);
    mGateway = Error::NotConfigured;
}

RemoteServiceEndpointResult RemoteEndpointManager::getEndpoint(RemoteServiceKind service) const
{
    const auto path = pathForService(service);
    if (!path)
    {
        return Error::UnknownService;
    }

    const std::lock_guard lock(mMutex);
    if (const auto* error = std::get_if<Error>(&mGateway))
    {
        return *error;
    }
    const auto& origin = std::get<std::string>(mGateway);
    auto baseUrl = origin;
    baseUrl.append(*path);
    return RemoteServiceEndpoint{origin, std::move(baseUrl)};
}

}
