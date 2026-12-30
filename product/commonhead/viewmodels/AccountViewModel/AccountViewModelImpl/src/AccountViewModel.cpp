#include "AccountViewModel.h"

#include <utility>

#include <commonhead/CommonHeadFramework/ICommonHeadFramework.h>
#include <commonhead/ServiceLocator/IServiceLocator.h>
#include <commonhead/viewmodels/AccountViewModel/AccountViewModelCreator.h>
#include <ucf/services/AccountService/IAccountService.h>

namespace commonHead::viewModels {
namespace {

AccountSignInError toViewError(ucf::service::AccountError error)
{
    switch (error)
    {
    case ucf::service::AccountError::Busy: return AccountSignInError::Busy;
    case ucf::service::AccountError::AlreadySignedIn: return AccountSignInError::AlreadySignedIn;
    case ucf::service::AccountError::InvalidInput: return AccountSignInError::InvalidInput;
    case ucf::service::AccountError::InvalidCredentials: return AccountSignInError::InvalidCredentials;
    case ucf::service::AccountError::EmailTaken: return AccountSignInError::EmailTaken;
    case ucf::service::AccountError::AccountDisabled: return AccountSignInError::AccountDisabled;
    case ucf::service::AccountError::RateLimited: return AccountSignInError::RateLimited;
    case ucf::service::AccountError::ServerUnavailable: return AccountSignInError::ServerUnavailable;
    case ucf::service::AccountError::SignInRequired: return AccountSignInError::SignInRequired;
    case ucf::service::AccountError::VerificationFailed: return AccountSignInError::VerificationFailed;
    case ucf::service::AccountError::LocalDataUnavailable: return AccountSignInError::LocalDataUnavailable;
    default: return AccountSignInError::Failed;
    }
}

} // namespace

namespace impl {

std::shared_ptr<IAccountViewModel> createAccountViewModel(
    commonHead::ICommonHeadFrameworkWptr commonHeadFramework)
{
    return std::make_shared<AccountViewModel>(std::move(commonHeadFramework));
}

} // namespace impl

AccountViewModel::AccountViewModel(commonHead::ICommonHeadFrameworkWptr commonHeadFramework)
    : IAccountViewModel(std::move(commonHeadFramework))
{
}

std::string AccountViewModel::getViewModelName() const
{
    return "AccountViewModel";
}

void AccountViewModel::init()
{
    if (const auto service = lockService())
    {
        service->registerCallback(shared_from_this());
    }
}

std::shared_ptr<ucf::service::IAccountService> AccountViewModel::lockService() const
{
    const auto framework = getCommonHeadFramework().lock();
    const auto locator = framework ? framework->getServiceLocator() : nullptr;
    return locator ? locator->getAccountService().lock() : nullptr;
}


void AccountViewModel::signInLastAccount()
{
    const auto service = lockService();
    if (!service)
    {
        finishSignIn(AccountSignInKind::Startup, {AccountSignInStatus::Failed, AccountSignInError::Failed});
        return;
    }

    service->readLastAccountId([self = weak_from_this(), weakService = std::weak_ptr{service}](
        ucf::service::AccountResult<std::optional<ucf::service::AccountId>> result) {
        const auto viewModel = self.lock();
        if (!viewModel)
        {
            return;
        }
        if (const auto* error = std::get_if<ucf::service::AccountError>(&result))
        {
            viewModel->finishSignIn(AccountSignInKind::Startup, {AccountSignInStatus::Failed, toViewError(*error)});
            return;
        }
        const auto& accountId = std::get<std::optional<ucf::service::AccountId>>(result);
        if (!accountId)
        {
            viewModel->finishSignIn(AccountSignInKind::Startup, {AccountSignInStatus::NoSavedAccount, std::nullopt});
            return;
        }
        const auto accountService = weakService.lock();
        if (!accountService)
        {
            viewModel->finishSignIn(AccountSignInKind::Startup, {AccountSignInStatus::Failed, AccountSignInError::Failed});
            return;
        }

        viewModel->fireNotification(&IAccountViewModelCallback::onStartupSignInStarted);
        auto complete = viewModel->signInCompletion(AccountSignInKind::Startup);
        if (*accountId == ucf::service::GuestAccountId)
        {
            accountService->signInAsGuest(std::move(complete));
        }
        else
        {
            accountService->signIn(ucf::service::SavedSignIn{*accountId}, std::move(complete));
        }
    });
}

void AccountViewModel::signInAsGuest()
{
    if (const auto service = lockService())
    {
        service->signInAsGuest(signInCompletion(AccountSignInKind::Guest));
    }
    else
    {
        finishSignIn(AccountSignInKind::Guest, {AccountSignInStatus::Failed, AccountSignInError::Failed});
    }
}

void AccountViewModel::signIn(std::string email, std::string password)
{
    if (const auto service = lockService())
    {
        service->signIn(ucf::service::PasswordSignIn{std::move(email), std::move(password)},
                        signInCompletion(AccountSignInKind::Password));
    }
    else
    {
        finishSignIn(AccountSignInKind::Password, {AccountSignInStatus::Failed, AccountSignInError::Failed});
    }
}

void AccountViewModel::registerAndSignIn(std::string email, std::string password, std::string displayName)
{
    const auto service = lockService();
    if (!service)
    {
        finishSignIn(AccountSignInKind::Registration, {AccountSignInStatus::Failed, AccountSignInError::Failed});
        return;
    }
    ucf::service::Registration registration{{std::move(email), std::move(password)}, std::move(displayName)};
    auto credentials = registration.credentials;
    service->registerAccount(std::move(registration),
        [self = weak_from_this(), weakService = std::weak_ptr{service}, credentials = std::move(credentials)](
            ucf::service::AccountResult<ucf::service::Account> result) mutable {
            const auto viewModel = self.lock();
            if (!viewModel)
            {
                return;
            }
            if (const auto* error = std::get_if<ucf::service::AccountError>(&result))
            {
                viewModel->finishSignIn(AccountSignInKind::Registration, {AccountSignInStatus::Failed, toViewError(*error)});
            }
            else if (const auto accountService = weakService.lock())
            {
                accountService->signIn(std::move(credentials), viewModel->signInCompletion(AccountSignInKind::Registration, true));
            }
            else
            {
                viewModel->finishSignIn(AccountSignInKind::Registration,
                    {AccountSignInStatus::AccountCreated, AccountSignInError::Failed});
            }
        });
}

ucf::service::SignInCompletion AccountViewModel::signInCompletion(AccountSignInKind kind, bool created)
{
    return [self = weak_from_this(), kind, created](ucf::service::AccountResult<ucf::service::AccountSession> result) {
        if (const auto viewModel = self.lock())
        {
            if (const auto* error = std::get_if<ucf::service::AccountError>(&result))
            {
                viewModel->finishSignIn(kind,
                    {created ? AccountSignInStatus::AccountCreated : AccountSignInStatus::Failed, toViewError(*error)});
            }
            else
            {
                viewModel->finishSignIn(kind, {AccountSignInStatus::SignedIn, std::nullopt});
            }
        }
    };
}

void AccountViewModel::finishSignIn(AccountSignInKind kind, const AccountSignInResult& result)
{
    fireNotification(&IAccountViewModelCallback::onSignInFinished, kind, result);
}

void AccountViewModel::signOut()
{
    if (const auto service = lockService())
    {
        service->signOut([self = weak_from_this()](ucf::service::AccountResult<std::monostate> result) {
            if (const auto viewModel = self.lock())
            {
                const auto* error = std::get_if<ucf::service::AccountError>(&result);
                const auto outcome = !error ? AccountSignOutResult::SignedOut
                    : *error == ucf::service::AccountError::Busy ? AccountSignOutResult::Busy : AccountSignOutResult::Failed;
                viewModel->fireNotification(&IAccountViewModelCallback::onSignOutFinished, outcome);
            }
        });
    }
    else
    {
        fireNotification(&IAccountViewModelCallback::onSignOutFinished, AccountSignOutResult::Failed);
    }
}

std::optional<AccountSummary> AccountViewModel::currentAccount() const
{
    const auto service = lockService();
    const auto current = service ? service->currentSession() : std::nullopt;
    if (!current)
    {
        return std::nullopt;
    }
    const bool guest = current->account.kind == ucf::service::AccountKind::Guest;
    return AccountSummary{current->account.id, current->account.displayName, guest};
}

void AccountViewModel::onAccountSessionStarted(const ucf::service::AccountSession&)
{
    fireNotification(&IAccountViewModelCallback::onAccountSessionChanged, AccountSessionChange::SignedIn);
}

void AccountViewModel::onAccountSessionEnded(const ucf::service::AccountSession&, ucf::service::AccountSessionEndReason reason)
{
    const auto change = reason == ucf::service::AccountSessionEndReason::CredentialsRejected
        ? AccountSessionChange::SignInRequired : AccountSessionChange::SignedOut;
    fireNotification(&IAccountViewModelCallback::onAccountSessionChanged, change);
}

void AccountViewModel::onAccountSessionSwitched(const ucf::service::AccountSession&, const ucf::service::AccountSession& current)
{
    onAccountSessionStarted(current);
}

} // namespace commonHead::viewModels
