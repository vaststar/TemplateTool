#pragma once

#include <optional>
#include <string>
#include <vector>

#include <commonhead/utilities/VMNotificationHelper/IVMNotificationHelper.h>
#include <commonhead/viewmodels/ViewModelCore/IViewModel.h>

namespace commonHead::viewModels {

struct AccountInfo
{
    std::string userId;
    std::optional<std::string> displayName;
    std::optional<std::string> username;
    std::optional<std::string> email;

    bool operator==(const AccountInfo&) const = default;
};

enum class AccountLoginResult
{
    Failed,
    SignedIn,
    SignedInRememberFailed,
    ServiceUnavailable
};

enum class AccountAutoLoginEvent
{
    Started,
    SignedIn,
    NoRememberedAccount,
    Failed,
    Busy
};

enum class AccountLogoutResult
{
    SignedOut,
    NoSession,
    Busy,
    RememberUpdateFailed,
    StorageReleaseFailed,
    ServiceUnavailable
};

class IAccountViewModelCallback
{
public:
    virtual ~IAccountViewModelCallback() = default;

    // Query currentAccount() for the new state. Delivered on the service callback thread.
    virtual void onAccountChanged() = 0;

    virtual void onDisplayNameUpdateFinished(const std::string& /*requestId*/, bool /*updated*/) {}

    // May arrive on a worker or inline with tryAutoLogin().
    virtual void onAutoLoginEvent(AccountAutoLoginEvent /*event*/) {}

    // May arrive on a worker or inline with login().
    virtual void onLoginFinished(const std::string& /*requestId*/, AccountLoginResult /*result*/) {}
};

class IAccountViewModel
    : public IViewModel
    , public virtual commonHead::utilities::IVMNotificationHelper<IAccountViewModelCallback>
{
public:
    using IViewModel::IViewModel;
    ~IAccountViewModel() override = default;

    // Returns the known accounts, or an empty list.
    [[nodiscard]] virtual std::vector<AccountInfo> listAccounts() const = 0;
    [[nodiscard]] virtual std::optional<AccountInfo> getAccount(const std::string& userId) const = 0;
    [[nodiscard]] virtual std::optional<std::string> createProfile(
        const std::optional<std::string>& displayName = std::nullopt) = 0;
    virtual void updateCurrentDisplayName(const std::optional<std::string>& displayName,
                                          const std::string& requestId) = 0;
    // Register a callback before trying auto-login to receive its events.
    virtual void tryAutoLogin() = 0;
    // Register a callback before requesting sign-in. The result carries the caller's request ID.
    virtual void login(const std::string& userId, bool remember, const std::string& requestId) = 0;
    [[nodiscard]] virtual AccountLogoutResult logout() = 0;
    // The active user ID, if there is a current session.
    [[nodiscard]] virtual std::optional<std::string> currentAccount() const = 0;
};

} // namespace commonHead::viewModels
