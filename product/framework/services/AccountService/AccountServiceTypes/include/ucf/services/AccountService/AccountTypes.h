#pragma once

#include <functional>
#include <optional>
#include <string>

namespace ucf::service {

// Locally generated key for users/<UserDataId>; remote users are mapped by server userId.
using UserDataId = std::string;

struct RemoteAccountIdentity
{
    std::string userId;
    std::string displayName;

    bool operator==(const RemoteAccountIdentity&) const = default;
};

struct UserSession
{
    UserDataId userDataId;
    std::string sessionId;
    std::string dbId;
    std::optional<RemoteAccountIdentity> remoteAccount{};
    bool remoteOnline = false;

    bool operator==(const UserSession&) const = default;
};

enum class UserDataOpenResult { Opened, NothingToRestore, SignInRequired, VerificationFailed, Busy, Failed };
enum class UserSessionCloseResult { Closed, NoSession, Busy, Failed };

enum class RemoteSignInResult
{
    SignedIn,
    Busy,
    InvalidInput,
    InvalidCredentials,
    EmailTaken,
    AccountDisabled,
    RateLimited,
    ServerUnavailable,
    LocalDataUnavailable,
    RegisteredSignInRequired,
    Failed,
    AlreadySignedIn
};

using UserDataOpenCompletion = std::function<void(UserDataOpenResult)>;
using RemoteSignInCompletion = std::function<void(RemoteSignInResult)>;

} // namespace ucf::service
