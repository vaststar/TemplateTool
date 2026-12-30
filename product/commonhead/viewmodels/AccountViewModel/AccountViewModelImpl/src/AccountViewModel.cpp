#include "AccountViewModel.h"

#include <utility>

#include <commonhead/CommonHeadFramework/ICommonHeadFramework.h>
#include <commonhead/ServiceLocator/IServiceLocator.h>
#include <commonhead/viewmodels/AccountViewModel/AccountViewModelCreator.h>
#include <ucf/services/AccountService/IAccountService.h>

namespace commonHead::viewModels {
namespace {

RemoteSignInResult toViewResult(ucf::service::RemoteSignInResult result)
{
    using ServiceResult = ucf::service::RemoteSignInResult;
    auto viewResult = RemoteSignInResult::Failed;
    switch (result)
    {
    case ServiceResult::SignedIn: viewResult = RemoteSignInResult::SignedIn; break;
    case ServiceResult::Busy: viewResult = RemoteSignInResult::Busy; break;
    case ServiceResult::InvalidInput: viewResult = RemoteSignInResult::InvalidInput; break;
    case ServiceResult::InvalidCredentials: viewResult = RemoteSignInResult::InvalidCredentials; break;
    case ServiceResult::EmailTaken: viewResult = RemoteSignInResult::EmailTaken; break;
    case ServiceResult::AccountDisabled: viewResult = RemoteSignInResult::AccountDisabled; break;
    case ServiceResult::RateLimited: viewResult = RemoteSignInResult::RateLimited; break;
    case ServiceResult::ServerUnavailable: viewResult = RemoteSignInResult::ServerUnavailable; break;
    case ServiceResult::LocalDataUnavailable: viewResult = RemoteSignInResult::LocalDataUnavailable; break;
    case ServiceResult::RegisteredSignInRequired: viewResult = RemoteSignInResult::RegisteredSignInRequired; break;
    case ServiceResult::AlreadySignedIn: viewResult = RemoteSignInResult::AlreadySignedIn; break;
    case ServiceResult::Failed: break;
    }
    return viewResult;
}

UserDataOpenResult toViewResult(ucf::service::UserDataOpenResult result)
{
    auto viewResult = UserDataOpenResult::Failed;
    switch (result)
    {
    case ucf::service::UserDataOpenResult::Opened: viewResult = UserDataOpenResult::Opened; break;
    case ucf::service::UserDataOpenResult::NothingToRestore: viewResult = UserDataOpenResult::NothingToRestore; break;
    case ucf::service::UserDataOpenResult::SignInRequired: viewResult = UserDataOpenResult::SignInRequired; break;
    case ucf::service::UserDataOpenResult::VerificationFailed: viewResult = UserDataOpenResult::VerificationFailed; break;
    case ucf::service::UserDataOpenResult::Busy: viewResult = UserDataOpenResult::Busy; break;
    case ucf::service::UserDataOpenResult::Failed: break;
    }
    return viewResult;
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


void AccountViewModel::restoreLastSession(UserDataOpenCompletion complete)
{
    if (const auto service = lockService())
    {
        service->restoreLastSession([complete = std::move(complete)](auto result) {
            if (complete) complete(toViewResult(result));
        });
    }
    else if (complete)
    {
        complete(UserDataOpenResult::Failed);
    }
}

void AccountViewModel::enterGuest(UserDataOpenCompletion complete)
{
    if (const auto service = lockService())
    {
        service->enterGuest([complete = std::move(complete)](auto result) {
            if (complete) complete(toViewResult(result));
        });
    }
    else if (complete)
    {
        complete(UserDataOpenResult::Failed);
    }
}

void AccountViewModel::signIn(std::string email, std::string password, RemoteSignInCompletion complete)
{
    if (const auto service = lockService())
    {
        service->signIn(std::move(email), std::move(password), [complete = std::move(complete)](auto result) {
            if (complete) complete(toViewResult(result));
        });
    }
    else if (complete)
    {
        complete(RemoteSignInResult::ServerUnavailable);
    }
}

void AccountViewModel::registerAndSignIn(std::string email, std::string password, std::string displayName,
                                         RemoteSignInCompletion complete)
{
    if (const auto service = lockService())
    {
        service->registerAndSignIn(std::move(email), std::move(password), std::move(displayName),
            [complete = std::move(complete)](auto result) {
                if (complete) complete(toViewResult(result));
            });
    }
    else if (complete)
    {
        complete(RemoteSignInResult::ServerUnavailable);
    }
}

UserSessionCloseResult AccountViewModel::closeUserSession()
{
    if (const auto service = lockService())
    {
        switch (service->closeUserSession())
        {
        case ucf::service::UserSessionCloseResult::Closed: return UserSessionCloseResult::Closed;
        case ucf::service::UserSessionCloseResult::NoSession: return UserSessionCloseResult::NoSession;
        case ucf::service::UserSessionCloseResult::Busy: return UserSessionCloseResult::Busy;
        case ucf::service::UserSessionCloseResult::Failed: break;
        }
    }
    return UserSessionCloseResult::Failed;
}

std::optional<std::string> AccountViewModel::currentUserDataId() const
{
    if (const auto service = lockService())
    {
        if (const auto session = service->currentSession())
        {
            return session->userDataId;
        }
    }
    return std::nullopt;
}

std::optional<ActiveAccount> AccountViewModel::currentAccount() const
{
    const auto service = lockService();
    const auto session = service ? service->currentSession() : std::nullopt;
    if (!session)
    {
        return std::nullopt;
    }
    if (const auto& user = session->remoteAccount)
    {
        return ActiveAccount{false, user->userId, user->displayName, !session->remoteOnline};
    }
    return ActiveAccount{};
}

void AccountViewModel::onUserSessionOpened(const ucf::service::UserSession&)
{
    fireNotification(&IAccountViewModelCallback::onUserSessionChanged);
}

void AccountViewModel::onUserSessionClosed(const ucf::service::UserSession&)
{
    fireNotification(&IAccountViewModelCallback::onUserSessionChanged);
}

} // namespace commonHead::viewModels
