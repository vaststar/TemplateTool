#pragma once

#include <optional>
#include <string>

#include <commonhead/utilities/VMNotificationHelper/IVMNotificationHelper.h>
#include <commonhead/viewmodels/ViewModelCore/IViewModel.h>

namespace commonHead::viewModels {

struct AccountSummary
{
    std::string accountId;
    std::string displayName;
    bool guest;
};

enum class AccountSessionChange { SignedIn, SignedOut, SignInRequired };

enum class AccountSignInKind { Startup, Guest, Password, Registration };
enum class AccountSignInStatus { SignedIn, NoSavedAccount, Failed, AccountCreated };

enum class AccountSignInError
{
    Busy,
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

struct AccountSignInResult
{
    AccountSignInStatus status;
    std::optional<AccountSignInError> error;
};

enum class AccountSignOutResult { SignedOut, Busy, Failed };

class IAccountViewModelCallback
{
public:
    virtual ~IAccountViewModelCallback() = default;
    virtual void onStartupSignInStarted() {}
    virtual void onSignInFinished(AccountSignInKind, const AccountSignInResult&) {}
    virtual void onSignOutFinished(AccountSignOutResult) {}
    virtual void onAccountSessionChanged(AccountSessionChange) {}
};

class IAccountViewModel
    : public IViewModel
    , public virtual commonHead::utilities::IVMNotificationHelper<IAccountViewModelCallback>
{
public:
    using IViewModel::IViewModel;
    ~IAccountViewModel() override = default;

    virtual void signInLastAccount() = 0;
    virtual void signInAsGuest() = 0;
    virtual void signIn(std::string email, std::string password) = 0;
    virtual void registerAndSignIn(std::string email, std::string password, std::string displayName) = 0;
    virtual void signOut() = 0;
    [[nodiscard]] virtual std::optional<AccountSummary> currentAccount() const = 0;
};

} // namespace commonHead::viewModels
