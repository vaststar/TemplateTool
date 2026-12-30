#pragma once

#include <algorithm>
#include <chrono>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <variant>

#include <ucf/utilities/UUIDUtils/UUIDUtils.h>

namespace ucf::service {

using AccountId = std::string;
using SessionId = std::string;
inline constexpr std::string_view GuestAccountId = "guest";

enum class AccountKind { Guest, Registered };
enum class AccountSessionEndReason { SignedOut, CredentialsRejected, DataUnavailable };

[[nodiscard]] inline bool isAccountId(const AccountId& id)
{
    return id == GuestAccountId || (std::ranges::all_of(id, [](char ch) {
        return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f') || ch == '-';
    }) && utilities::UUIDUtils::isValidUUID(id));
}

struct Account
{
    AccountId id;
    AccountKind kind;
    std::string displayName;

    bool operator==(const Account&) const = default;
};

struct AccountSession
{
    Account account;
    SessionId id;
    std::string dbId;

    bool operator==(const AccountSession&) const = default;
};

struct AccountAccessToken
{
    std::string value;
    std::chrono::steady_clock::time_point expiresAt;
};

struct AccountCredentials
{
    std::string refreshToken;
    std::optional<AccountAccessToken> accessToken;
};

struct PasswordSignIn
{
    std::string email;
    std::string password;
};

struct SavedSignIn
{
    AccountId accountId;
};

using SignInInput = std::variant<PasswordSignIn, SavedSignIn>;

struct Registration
{
    PasswordSignIn credentials;
    std::string displayName;
};

enum class AccountError
{
    Busy,
    NoSession,
    AlreadySignedIn,
    InvalidInput,
    InvalidCredentials,
    EmailTaken,
    AccountDisabled,
    RateLimited,
    ServerUnavailable,
    SignInRequired,
    VerificationFailed,
    LocalDataUnavailable,
    Failed
};

template <typename T>
using AccountResult = std::variant<T, AccountError>;

template <typename T>
using AccountCompletion = std::function<void(AccountResult<T>)>;

using SignInCompletion = AccountCompletion<AccountSession>;

} // namespace ucf::service
