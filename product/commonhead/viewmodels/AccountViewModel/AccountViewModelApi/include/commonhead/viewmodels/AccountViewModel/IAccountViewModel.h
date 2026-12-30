#pragma once

#include <functional>
#include <optional>
#include <string>

#include <commonhead/utilities/VMNotificationHelper/IVMNotificationHelper.h>
#include <commonhead/viewmodels/ViewModelCore/IViewModel.h>

namespace commonHead::viewModels {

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

struct ActiveAccount
{
    bool isGuest = true;
    std::string userId;
    std::string displayName;
    bool isOffline = false;
};

class IAccountViewModelCallback
{
public:
    virtual ~IAccountViewModelCallback() = default;
    virtual void onUserSessionChanged() {}
};

class IAccountViewModel
    : public IViewModel
    , public virtual commonHead::utilities::IVMNotificationHelper<IAccountViewModelCallback>
{
public:
    using IViewModel::IViewModel;
    ~IAccountViewModel() override = default;

    virtual void restoreLastSession(UserDataOpenCompletion complete) = 0;
    virtual void enterGuest(UserDataOpenCompletion complete) = 0;
    virtual void signIn(std::string email, std::string password, RemoteSignInCompletion complete) = 0;
    virtual void registerAndSignIn(std::string email, std::string password, std::string displayName,
                                   RemoteSignInCompletion complete) = 0;
    [[nodiscard]] virtual UserSessionCloseResult closeUserSession() = 0;
    [[nodiscard]] virtual std::optional<std::string> currentUserDataId() const = 0;
    [[nodiscard]] virtual std::optional<ActiveAccount> currentAccount() const = 0;
};

} // namespace commonHead::viewModels
