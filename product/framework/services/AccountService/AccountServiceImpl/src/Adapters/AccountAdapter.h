#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <variant>

#include <ucf/services/RemoteEndpointService/RemoteEndpointTypes.h>

namespace ucf::framework {
class ICoreFramework;
}

namespace ucf::adapter {

struct RemoteAccountUser
{
    std::string userId;
    std::string email;
    std::string displayName;
};

struct RemoteAccessToken
{
    std::string value;
    std::string gatewayOrigin;
};

struct RemoteRefreshToken
{
    std::string value;
    std::string gatewayOrigin;
};

struct RemoteAccountTokens
{
    RemoteAccessToken accessToken;
    RemoteRefreshToken refreshToken;
    std::chrono::seconds expiresIn;
};

struct RemoteAccountLogin
{
    RemoteAccountUser user;
    RemoteAccountTokens tokens;
};

struct RemoteAccountProfile
{
    std::string userId;
    std::string displayName;
};

enum class RemoteAccountErrorKind
{
    EndpointUnavailable,
    ServiceUnavailable,
    NetworkError,
    Timeout,
    CertificateError,
    Canceled,
    InvalidInput,
    CredentialOriginMismatch,
    EmailTaken,
    InvalidCredentials,
    InvalidRefreshToken,
    Unauthorized,
    AccountDisabled,
    RateLimited,
    RequestRejected,
    InvalidResponse
};

struct RemoteAccountError
{
    RemoteAccountErrorKind kind;
    int httpStatus = 0;
    std::uint32_t serviceCode = 0;
    std::optional<service::RemoteEndpointError> endpointError = std::nullopt;
};

template <typename T>
using RemoteAccountResult = std::variant<T, RemoteAccountError>;

template <typename T>
using RemoteAccountCallback = std::function<void(RemoteAccountResult<T>)>;

using RemoteAccountLoginResult = RemoteAccountResult<RemoteAccountLogin>;
using RemoteAccountLoginCallback = RemoteAccountCallback<RemoteAccountLogin>;

class AccountAdapter final
{
public:
    explicit AccountAdapter(std::weak_ptr<framework::ICoreFramework> coreFramework);

    // The callback receives an owned result and may run inline or on the network worker.
    // Like NetworkService callbacks, it must not throw.
    // Returns an empty request ID when rejected before submission.
    std::string registerAccount(const std::string& email, const std::string& password,
                                const std::string& displayName, RemoteAccountCallback<RemoteAccountUser> done) const;
    std::string login(const std::string& email, const std::string& password,
                      RemoteAccountLoginCallback done) const;
    std::string refresh(const RemoteRefreshToken& credential, RemoteAccountCallback<RemoteAccountTokens> done) const;
    std::string logout(const RemoteRefreshToken& credential, RemoteAccountCallback<bool> done) const;
    std::string getProfile(const RemoteAccessToken& credential, RemoteAccountCallback<RemoteAccountProfile> done) const;

private:
    const std::weak_ptr<framework::ICoreFramework> mCoreFramework;
};

}
