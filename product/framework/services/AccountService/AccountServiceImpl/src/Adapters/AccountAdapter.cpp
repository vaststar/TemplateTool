#include "AccountAdapter.h"

#include <algorithm>
#include <string_view>
#include <utility>

#include <ucf/CoreFramework/ICoreFramework.h>
#include <ucf/services/NetworkService/INetworkService.h>
#include <ucf/services/NetworkService/http/INetworkHttpManager.h>
#include <ucf/services/NetworkService/model/HttpRestRequest.h>
#include <ucf/services/NetworkService/model/HttpRestResponse.h>
#include <ucf/services/RemoteEndpointService/IRemoteEndpointService.h>
#include <ucf/utilities/JsonUtils/JsonValue.h>
#include <ucf/utilities/UUIDUtils/UUIDUtils.h>

namespace ucf::adapter {
namespace {

using namespace service::network::http;
using service::RemoteServiceKind;
using utilities::JsonValue;
using Error = RemoteAccountErrorKind;

struct Route
{
    RemoteServiceKind service;
    HTTPMethod method;
    std::string_view path;
    int successStatus;
    int timeoutSeconds = 15;
};

struct Request
{
    Route route;
    JsonValue payload;
    std::optional<std::string_view> credentialOrigin = std::nullopt;
    std::optional<std::string_view> bearerToken = std::nullopt;
};

constexpr Route registerRoute{RemoteServiceKind::Auth, HTTPMethod::POST, "/register", 201};
constexpr Route loginRoute{RemoteServiceKind::Auth, HTTPMethod::POST, "/login", 200};
constexpr Route refreshRoute{RemoteServiceKind::Auth, HTTPMethod::POST, "/refresh", 200, 6};
constexpr Route logoutRoute{RemoteServiceKind::Auth, HTTPMethod::POST, "/logout", 200};
constexpr Route profileRoute{RemoteServiceKind::User, HTTPMethod::GET, "/me", 200};

Error transportError(ResponseErrorType error)
{
    switch (error)
    {
    case ResponseErrorType::TimeoutError: return Error::Timeout;
    case ResponseErrorType::TLSError: return Error::CertificateError;
    case ResponseErrorType::CanceledError: return Error::Canceled;
    default: return Error::NetworkError;
    }
}

Error serverError(int status, std::uint32_t code)
{
    switch (status)
    {
    case 400: return Error::InvalidInput;
    case 401:
        switch (code)
        {
        case 40103: return Error::InvalidCredentials;
        case 40104: return Error::InvalidRefreshToken;
        default: return Error::Unauthorized;
        }
    case 403: return code == 40302 ? Error::AccountDisabled : Error::RequestRejected;
    case 409: return code == 40901 ? Error::EmailTaken : Error::RequestRejected;
    case 429: return Error::RateLimited;
    default:
        if (status >= 500 && status < 600)
        {
            return Error::ServiceUnavailable;
        }
        if (status >= 400 && status < 500)
        {
            return Error::RequestRejected;
        }
        return Error::InvalidResponse;
    }
}

std::variant<JsonValue, RemoteAccountError> decodeResponse(const HttpRestResponse& response, int expectedStatus)
{
    const int status = response.getHttpResponseCode();
    if (const auto error = response.getErrorData())
    {
        return RemoteAccountError{transportError(error->errorType), status};
    }

    const auto envelope = JsonValue::parse(response.getResponseBody());
    const auto code = envelope.get("code").asUInt32();
    if (status != expectedStatus)
    {
        const auto serviceCode = code.value_or(0);
        return RemoteAccountError{serverError(status, serviceCode), status, serviceCode};
    }
    if (!code || *code != 0)
    {
        return RemoteAccountError{Error::InvalidResponse, status, code.value_or(0)};
    }
    return envelope.get("data");
}

bool isUserId(const std::string& id)
{
    return std::all_of(id.begin(), id.end(), [](unsigned char ch) { return ch < 0x80; })
        && utilities::UUIDUtils::isValidUUID(id);
}

bool isHeaderToken(std::string_view token)
{
    return !token.empty() && std::all_of(token.begin(), token.end(), [](unsigned char ch) {
        return ch > 0x20 && ch < 0x7f;
    });
}

std::optional<RemoteAccountUser> parseUser(const JsonValue& data)
{
    auto userId = data.get("id").asString();
    auto email = data.get("email").asString();
    auto name = data.get("name").asString();
    if (!userId || !isUserId(*userId) || !email || email->empty() || !name)
    {
        return std::nullopt;
    }
    return RemoteAccountUser{std::move(*userId), std::move(*email), std::move(*name)};
}

std::optional<RemoteAccountTokens> parseTokens(const JsonValue& data, const std::string& gatewayOrigin)
{
    auto accessToken = data.get("access_token").asString();
    auto refreshToken = data.get("refresh_token").asString();
    const auto expiresIn = data.get("expires_in").asUInt32();
    if (!accessToken || !isHeaderToken(*accessToken) || !refreshToken || refreshToken->empty() ||
        !expiresIn || *expiresIn == 0)
    {
        return std::nullopt;
    }
    return RemoteAccountTokens{
        {std::move(*accessToken), gatewayOrigin},
        {std::move(*refreshToken), gatewayOrigin},
        std::chrono::seconds(*expiresIn)
    };
}

std::optional<RemoteAccountLogin> parseLogin(const JsonValue& data, const std::string& gatewayOrigin)
{
    auto user = parseUser(data.get("user"));
    auto tokens = parseTokens(data.get("tokens"), gatewayOrigin);
    if (!user || !tokens)
    {
        return std::nullopt;
    }
    return RemoteAccountLogin{std::move(*user), std::move(*tokens)};
}

std::optional<RemoteAccountProfile> parseProfile(const JsonValue& data, const std::string&)
{
    auto userId = data.get("user_id").asString();
    auto displayName = data.get("display_name").asString();
    if (!userId || !isUserId(*userId) || !displayName)
    {
        return std::nullopt;
    }
    return RemoteAccountProfile{std::move(*userId), std::move(*displayName)};
}

std::optional<bool> parseLogout(const JsonValue& data, const std::string&)
{
    if (data.get("ok").asBool().value_or(false))
    {
        return true;
    }
    return std::nullopt;
}

template <typename T, typename Parser>
std::string sendRequest(const std::weak_ptr<framework::ICoreFramework>& coreFramework,
                        const Request& request, Parser parse, RemoteAccountCallback<T> done)
{
    if (request.bearerToken && !isHeaderToken(*request.bearerToken))
    {
        done(RemoteAccountError{Error::InvalidInput});
        return {};
    }

    const auto core = coreFramework.lock();
    const auto endpoints = core ? core->getService<service::IRemoteEndpointService>().lock() : nullptr;
    if (!endpoints)
    {
        done(RemoteAccountError{Error::EndpointUnavailable});
        return {};
    }

    const auto resolved = endpoints->getEndpoint(request.route.service);
    if (const auto* error = std::get_if<service::RemoteEndpointError>(&resolved))
    {
        done(RemoteAccountError{Error::EndpointUnavailable, 0, 0, *error});
        return {};
    }
    const auto& endpoint = std::get<service::RemoteServiceEndpoint>(resolved);
    if (request.credentialOrigin && *request.credentialOrigin != endpoint.origin)
    {
        done(RemoteAccountError{Error::CredentialOriginMismatch});
        return {};
    }

    const auto network = core->getService<service::INetworkService>().lock();
    const auto httpManager = network ? network->getNetworkHttpManager().lock() : nullptr;
    if (!httpManager)
    {
        done(RemoteAccountError{Error::ServiceUnavailable});
        return {};
    }

    auto uri = endpoint.baseUrl;
    uri.append(request.route.path);
    const bool hasBody = !request.payload.isNull();
    NetworkHttpHeaders headers{{"Accept", "application/json"}};
    if (hasBody)
    {
        headers.emplace_back("Content-Type", "application/json");
    }
    if (request.bearerToken)
    {
        headers.emplace_back("Authorization", "Bearer " + std::string(*request.bearerToken));
    }

    HttpRestRequest restRequest(request.route.method, uri, headers,
                                hasBody ? request.payload.dump() : std::string{}, request.route.timeoutSeconds);
    restRequest.setFollowRedirects(false);

    const auto requestId = restRequest.getRequestId();
    httpManager->sendHttpRestRequest(restRequest,
        [expectedStatus = request.route.successStatus, gatewayOrigin = endpoint.origin,
         parse, done = std::move(done)](const HttpRestResponse& response) {
            const auto decoded = decodeResponse(response, expectedStatus);
            if (const auto* error = std::get_if<RemoteAccountError>(&decoded))
            {
                done(*error);
                return;
            }
            if (auto result = parse(std::get<JsonValue>(decoded), gatewayOrigin))
            {
                done(std::move(*result));
                return;
            }
            done(RemoteAccountError{Error::InvalidResponse, response.getHttpResponseCode()});
        });
    return requestId;
}

}

AccountAdapter::AccountAdapter(std::weak_ptr<framework::ICoreFramework> coreFramework)
    : mCoreFramework(std::move(coreFramework))
{
}

std::string AccountAdapter::registerAccount(const std::string& email, const std::string& password,
                                            const std::string& displayName,
                                            RemoteAccountCallback<RemoteAccountUser> done) const
{
    const Request request{registerRoute, JsonValue::object({
        {"email", email}, {"password", password}, {"name", displayName}})};
    return sendRequest(mCoreFramework, request,
        [](const JsonValue& data, const std::string&) { return parseUser(data); }, std::move(done));
}

std::string AccountAdapter::login(const std::string& email, const std::string& password,
                                  RemoteAccountLoginCallback done) const
{
    const Request request{loginRoute, JsonValue::object({{"email", email}, {"password", password}})};
    return sendRequest(mCoreFramework, request, parseLogin, std::move(done));
}

std::string AccountAdapter::refresh(const RemoteRefreshToken& credential,
                                    RemoteAccountCallback<RemoteAccountTokens> done) const
{
    if (credential.value.empty())
    {
        done(RemoteAccountError{Error::InvalidInput});
        return {};
    }

    const Request request{refreshRoute, JsonValue::object({{"refresh_token", credential.value}}), credential.gatewayOrigin};
    return sendRequest(mCoreFramework, request, parseTokens, std::move(done));
}

std::string AccountAdapter::logout(const RemoteRefreshToken& credential, RemoteAccountCallback<bool> done) const
{
    if (credential.value.empty())
    {
        done(RemoteAccountError{Error::InvalidInput});
        return {};
    }

    const Request request{logoutRoute, JsonValue::object({{"refresh_token", credential.value}}), credential.gatewayOrigin};
    return sendRequest(mCoreFramework, request, parseLogout, std::move(done));
}

std::string AccountAdapter::getProfile(const RemoteAccessToken& credential,
                                       RemoteAccountCallback<RemoteAccountProfile> done) const
{
    const Request request{profileRoute, JsonValue{}, credential.gatewayOrigin, credential.value};
    return sendRequest(mCoreFramework, request, parseProfile, std::move(done));
}

}
