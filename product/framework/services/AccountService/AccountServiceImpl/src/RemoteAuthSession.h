#pragma once

#include <functional>
#include <optional>

#include <ucf/CoreFramework/ICoreFramework.h>
#include <ucf/services/AccountService/AccountTypes.h>

#include "Adapters/AccountAdapter.h"

namespace ucf::service {

using RemoteRestoreOutcome = std::variant<adapter::RemoteAccountTokens, adapter::RemoteRefreshToken, UserDataOpenResult>;

struct RemoteSignInOutcome
{
    std::variant<RemoteSignInResult, adapter::RemoteAccountLogin> result;
    bool registered = false;
};

class RemoteAuthSession final
{
public:
    using Completion = std::function<void(RemoteSignInOutcome)>;
    using IsActive = std::function<bool()>;

    explicit RemoteAuthSession(framework::ICoreFrameworkWPtr coreFramework);
    void authenticate(std::string email, std::string password, std::optional<std::string> registrationName,
                      IsActive isActive, Completion complete) const;

    void refresh(adapter::RemoteRefreshToken token, std::function<void(RemoteRestoreOutcome)> complete) const;

    // AccountManager changes the active credentials with the local data session.
    void activate(adapter::RemoteAccountTokens tokens);
    void activateOffline(adapter::RemoteRefreshToken token);
    void signOut() noexcept;

private:
    const adapter::AccountAdapter mAdapter;
    std::optional<adapter::RemoteAccountTokens> mTokens;
    std::optional<adapter::RemoteRefreshToken> mOfflineToken;
};

} // namespace ucf::service
