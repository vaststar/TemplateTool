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

struct AccountUser
{
    std::string userId;
    std::string email;
    std::string displayName;
};

struct AccessToken
{
    std::string value;
};

struct RefreshToken
{
    std::string value;
};

struct AccountTokens
{
    AccessToken accessToken;
    RefreshToken refreshToken;
    std::chrono::seconds expiresIn;
};

struct AccountLogin
{
    AccountUser user;
    AccountTokens tokens;
};

struct AccountProfile
{
    std::string userId;
    std::string displayName;
};

enum class AccountErrorKind
{
    EndpointUnavailable,
    ServiceUnavailable,
    NetworkError,
    Timeout,
    CertificateError,
    Canceled,
    InvalidInput,
    EmailTaken,
    InvalidCredentials,
    InvalidRefreshToken,
    Unauthorized,
    AccountDisabled,
    RateLimited,
    RequestRejected,
    InvalidResponse
};

struct AccountError
{
    AccountErrorKind kind;
    int httpStatus = 0;
    std::uint32_t serviceCode = 0;
    std::optional<service::RemoteEndpointError> endpointError = std::nullopt;
};

template <typename T>
using AccountResult = std::variant<T, AccountError>;

template <typename T>
using AccountCallback = std::function<void(AccountResult<T>)>;

using AccountLoginResult = AccountResult<AccountLogin>;
using AccountLoginCallback = AccountCallback<AccountLogin>;

class AccountAdapter final
{
public:
    explicit AccountAdapter(std::weak_ptr<framework::ICoreFramework> coreFramework);

    // The callback receives an owned result and may run inline or on the network worker.
    // Like NetworkService callbacks, it must not throw.
    // Returns an empty request ID when rejected before submission.
    std::string registerAccount(const std::string& email, const std::string& password,
                                const std::string& displayName, AccountCallback<AccountUser> done) const;
    std::string login(const std::string& email, const std::string& password,
                      AccountLoginCallback done) const;
    std::string refresh(const RefreshToken& credential, AccountCallback<AccountTokens> done) const;
    std::string logout(const RefreshToken& credential, AccountCallback<bool> done) const;
    std::string getProfile(const AccessToken& credential, AccountCallback<AccountProfile> done) const;

private:
    const std::weak_ptr<framework::ICoreFramework> mCoreFramework;
};

}
