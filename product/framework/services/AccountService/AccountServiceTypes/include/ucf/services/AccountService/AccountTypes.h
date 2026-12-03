#pragma once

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

enum class LocalLoginResult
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

struct UserSession
{
    std::string userId;
    std::string sessionId;
    std::string dbId;
};

} // namespace ucf::service
