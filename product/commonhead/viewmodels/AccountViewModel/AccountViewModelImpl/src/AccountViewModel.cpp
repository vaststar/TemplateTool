#include "AccountViewModel.h"

#include <utility>

#include <commonhead/CommonHeadFramework/ICommonHeadFramework.h>
#include <commonhead/ServiceLocator/IServiceLocator.h>
#include <commonhead/viewmodels/AccountViewModel/AccountViewModelCreator.h>
#include <ucf/services/AccountService/IAccountService.h>

namespace commonHead::viewModels {

namespace {

AccountAutoLoginEvent accountAutoLoginEvent(ucf::service::AutoLoginEvent event)
{
    using ucf::service::AutoLoginEvent;
    switch (event)
    {
    case AutoLoginEvent::Started:
        return AccountAutoLoginEvent::Started;
    case AutoLoginEvent::SignedIn:
    case AutoLoginEvent::AlreadySignedIn:
        return AccountAutoLoginEvent::SignedIn;
    case AutoLoginEvent::NoRememberedAccount:
        return AccountAutoLoginEvent::NoRememberedAccount;
    case AutoLoginEvent::Failed:
        return AccountAutoLoginEvent::Failed;
    case AutoLoginEvent::Busy:
        return AccountAutoLoginEvent::Busy;
    }
    return AccountAutoLoginEvent::Failed;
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

std::vector<std::string> AccountViewModel::listLocalProfiles() const
{
    if (const auto service = lockService())
    {
        return service->listLocalProfiles();
    }
    return {};
}

std::optional<std::string> AccountViewModel::createLocalProfile()
{
    if (const auto service = lockService())
    {
        return service->createLocalProfile();
    }
    return std::nullopt;
}

void AccountViewModel::tryAutoLogin()
{
    const auto service = lockService();
    if (!service)
    {
        fireNotification(&IAccountViewModelCallback::onAutoLoginEvent, AccountAutoLoginEvent::Failed);
        return;
    }

    // Subscribe to the service that receives the request, even if it became available after init().
    service->registerCallback(shared_from_this());
    service->tryAutoLogin();
}

AccountLoginResult AccountViewModel::loginLocalProfile(const std::string& profileId, bool remember)
{
    const auto service = lockService();
    if (!service)
    {
        return AccountLoginResult::ServiceUnavailable;
    }

    switch (service->loginLocalProfile(profileId, remember))
    {
    case ucf::service::LocalLoginResult::SignedIn:
        return AccountLoginResult::SignedIn;
    case ucf::service::LocalLoginResult::SignedInRememberFailed:
        return AccountLoginResult::SignedInRememberFailed;
    case ucf::service::LocalLoginResult::Failed:
        return AccountLoginResult::Failed;
    }
    return AccountLoginResult::Failed;
}

AccountLogoutResult AccountViewModel::logout()
{
    const auto service = lockService();
    if (!service)
    {
        return AccountLogoutResult::ServiceUnavailable;
    }

    switch (service->logout())
    {
    case ucf::service::LogoutResult::SignedOut:
        return AccountLogoutResult::SignedOut;
    case ucf::service::LogoutResult::NoSession:
        return AccountLogoutResult::NoSession;
    case ucf::service::LogoutResult::Busy:
        return AccountLogoutResult::Busy;
    case ucf::service::LogoutResult::RememberUpdateFailed:
        return AccountLogoutResult::RememberUpdateFailed;
    case ucf::service::LogoutResult::StorageReleaseFailed:
        return AccountLogoutResult::StorageReleaseFailed;
    }
    return AccountLogoutResult::StorageReleaseFailed;
}

std::optional<std::string> AccountViewModel::currentAccount() const
{
    if (const auto service = lockService())
    {
        if (const auto session = service->currentSession())
        {
            return session->userId;
        }
    }
    return std::nullopt;
}

void AccountViewModel::onAutoLoginEvent(ucf::service::AutoLoginEvent event)
{
    fireNotification(&IAccountViewModelCallback::onAutoLoginEvent, accountAutoLoginEvent(event));
}

void AccountViewModel::onUserSessionReady(const ucf::service::UserSession&)
{
    fireNotification(&IAccountViewModelCallback::onAccountChanged);
}

void AccountViewModel::onUserSessionEnded(const ucf::service::UserSession&)
{
    fireNotification(&IAccountViewModelCallback::onAccountChanged);
}

} // namespace commonHead::viewModels
