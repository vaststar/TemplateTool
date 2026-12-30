#include <cstdlib>
#include <optional>
#include <string>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <ucf/CoreFramework/CoreFrameworkCreator.h>
#include <ucf/CoreFramework/ICoreFramework.h>
#include <ucf/services/RemoteEndpointService/IRemoteEndpointService.h>
#include <ucf/services/RemoteEndpointService/RemoteEndpointServiceCreator.h>

namespace {

using namespace ucf::service;
using Error = RemoteEndpointError;

class ScopedEnvironment
{
public:
    ScopedEnvironment(const char* name, const char* value) : mName(name)
    {
        if (const auto* previous = std::getenv(mName))
        {
            mPrevious = previous;
        }
        REQUIRE(set(value) == 0);
    }

    ~ScopedEnvironment() { set(mPrevious ? mPrevious->c_str() : nullptr); }

private:
    int set(const char* value) const
    {
#if defined(_WIN32)
        return _putenv_s(mName, value ? value : "");
#else
        return value ? setenv(mName, value, 1) : unsetenv(mName);
#endif
    }

    const char* mName;
    std::optional<std::string> mPrevious;
};

struct RemoteEndpointFixture
{
    const ucf::framework::ICoreFrameworkPtr core = ucf::framework::createCoreFramework();
    const std::shared_ptr<IRemoteEndpointService> endpointService = impl::createRemoteEndpointService();

    RemoteEndpointFixture()
    {
        core->initCoreFramework();
        core->registerService<IRemoteEndpointService>(endpointService);
        core->initServices();
    }

    ~RemoteEndpointFixture() { core->exitCoreFramework(); }
};

}

TEST_CASE("Remote endpoint service resolves gateway routes by service kind", "[RemoteEndpointService]")
{
    const ScopedEnvironment gateway("TEMPLATETOOL_SERVER_URL", "https://GATEWAY.INVALID:9443/");
    const RemoteEndpointFixture fixture;

    const auto [service, suffix] = GENERATE(table<RemoteServiceKind, const char*>({
        {RemoteServiceKind::Auth, "/api/auth"},
        {RemoteServiceKind::User, "/api/users"},
        {RemoteServiceKind::Conversation, "/api/conversations"},
        {RemoteServiceKind::File, "/api/files"}
    }));
    const auto result = fixture.endpointService->getEndpoint(service);
    REQUIRE(std::holds_alternative<RemoteServiceEndpoint>(result));
    const auto& endpoint = std::get<RemoteServiceEndpoint>(result);
    CHECK(endpoint.origin == "https://gateway.invalid:9443");
    CHECK(endpoint.baseUrl == std::string("https://gateway.invalid:9443") + suffix);
}

TEST_CASE("Remote endpoint service defaults to the local HTTPS gateway", "[RemoteEndpointService]")
{
    const auto* value = GENERATE(as<const char*>{}, nullptr, "");
    const ScopedEnvironment gateway("TEMPLATETOOL_SERVER_URL", value);
    const RemoteEndpointFixture fixture;

    const auto result = fixture.endpointService->getEndpoint(RemoteServiceKind::Auth);
    REQUIRE(std::holds_alternative<RemoteServiceEndpoint>(result));
    const auto& endpoint = std::get<RemoteServiceEndpoint>(result);
    CHECK(endpoint.origin == "https://localhost:8443");
    CHECK(endpoint.baseUrl == "https://localhost:8443/api/auth");
}

TEST_CASE("Remote endpoint service reports an invalid configured origin", "[RemoteEndpointService]")
{
    const auto [address, expected] = GENERATE(table<const char*, Error>({
        {"http://localhost:8443", Error::InvalidOrigin},
        {"https://localhost:8443/api", Error::InvalidOrigin}
    }));
    const ScopedEnvironment gateway("TEMPLATETOOL_SERVER_URL", address);
    const RemoteEndpointFixture fixture;

    const auto result = fixture.endpointService->getEndpoint(RemoteServiceKind::Auth);
    REQUIRE(std::holds_alternative<Error>(result));
    CHECK(std::get<Error>(result) == expected);
}
