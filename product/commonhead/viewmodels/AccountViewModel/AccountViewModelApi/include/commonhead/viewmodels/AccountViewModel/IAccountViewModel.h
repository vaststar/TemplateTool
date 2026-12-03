#pragma once

#include <optional>
#include <string>
#include <vector>

#include <commonhead/utilities/VMNotificationHelper/IVMNotificationHelper.h>
#include <commonhead/viewmodels/ViewModelCore/IViewModel.h>

namespace commonHead::viewModels {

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

    // May arrive on a worker or inline with tryAutoLogin().
    virtual void onAutoLoginEvent(AccountAutoLoginEvent /*event*/) {}
};

class IAccountViewModel
    : public IViewModel
    , public virtual commonHead::utilities::IVMNotificationHelper<IAccountViewModelCallback>
{
public:
    using IViewModel::IViewModel;
    ~IAccountViewModel() override = default;

    // Returns the available local profile IDs, or an empty list.
    [[nodiscard]] virtual std::vector<std::string> listLocalProfiles() const = 0;
    [[nodiscard]] virtual std::optional<std::string> createLocalProfile() = 0;
    // Register a callback before trying auto-login to receive its events.
    virtual void tryAutoLogin() = 0;
    [[nodiscard]] virtual AccountLoginResult loginLocalProfile(const std::string& profileId, bool remember) = 0;
    [[nodiscard]] virtual AccountLogoutResult logout() = 0;
    // The active profile ID, if there is a current session.
    [[nodiscard]] virtual std::optional<std::string> currentAccount() const = 0;
};

} // namespace commonHead::viewModels
