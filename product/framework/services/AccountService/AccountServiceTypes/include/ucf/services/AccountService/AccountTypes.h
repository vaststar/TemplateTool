#pragma once

#include <optional>
#include <string>

namespace ucf::service {

enum class AutoLoginEvent
{
    Started,
    SignedIn,
    NoRememberedAccount,
    AlreadySignedIn,
    Failed,
    Busy
};

enum class LoginResult
{
    Failed,
    SignedIn,
    SignedInRememberFailed // The session is active; the previous remember preference was retained.
};

enum class LogoutResult
{
    SignedOut,
    NoSession,
    Busy,
    RememberUpdateFailed,
    StorageReleaseFailed
};

struct AccountInfo
{
    std::string userId;
    std::optional<std::string> displayName;
    std::optional<std::string> username;
    std::optional<std::string> email;

    bool operator==(const AccountInfo&) const = default;
};

struct UserSession
{
    std::string userId;
    std::string sessionId;
    std::string dbId;
};

} // namespace ucf::service
