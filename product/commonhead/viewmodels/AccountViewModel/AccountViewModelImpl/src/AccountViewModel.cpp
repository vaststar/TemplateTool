#include "AccountViewModel.h"

#include <utility>

#include <commonhead/CommonHeadFramework/ICommonHeadFramework.h>
#include <commonhead/ServiceLocator/IServiceLocator.h>
#include <commonhead/viewmodels/AccountViewModel/AccountViewModelCreator.h>
#include <ucf/services/AccountService/IAccountService.h>

namespace commonHead::viewModels {

namespace {

AccountInfo toAccountInfo(const ucf::service::AccountInfo& info)
{
    return {info.userId, info.displayName, info.username, info.email};
}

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

AccountLoginResult accountLoginResult(ucf::service::LoginResult result)
{
    using ucf::service::LoginResult;
    switch (result)
    {
    case LoginResult::SignedIn:
        return AccountLoginResult::SignedIn;
    case LoginResult::SignedInRememberFailed:
        return AccountLoginResult::SignedInRememberFailed;
    case LoginResult::Failed:
        return AccountLoginResult::Failed;
    }
    return AccountLoginResult::Failed;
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

std::vector<AccountInfo> AccountViewModel::listAccounts() const
{
    const auto service = lockService();
    if (!service)
    {
        return {};
    }

    const auto accounts = service->listAccounts();
    std::vector<AccountInfo> results;
    results.reserve(accounts.size());
    for (const auto& account : accounts)
    {
        results.push_back(toAccountInfo(account));
    }
    return results;
}

std::optional<AccountInfo> AccountViewModel::getAccount(const std::string& userId) const
{
    if (const auto service = lockService())
    {
        if (const auto account = service->getAccount(userId))
        {
            return toAccountInfo(*account);
        }
    }
    return std::nullopt;
}

std::optional<std::string> AccountViewModel::createProfile(const std::optional<std::string>& displayName)
{
    if (const auto service = lockService())
    {
        return service->createProfile(displayName);
    }
    return std::nullopt;
}

void AccountViewModel::updateCurrentDisplayName(
    const std::optional<std::string>& displayName, const std::string& requestId)
{
    const auto service = lockService();
    if (!service)
    {
        fireNotification(&IAccountViewModelCallback::onDisplayNameUpdateFinished, requestId, false);
        return;
    }

    service->registerCallback(shared_from_this());
    service->updateCurrentDisplayName(displayName, requestId);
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

void AccountViewModel::login(const std::string& userId, bool remember, const std::string& requestId)
{
    const auto service = lockService();
    if (!service)
    {
        fireNotification(&IAccountViewModelCallback::onLoginFinished, requestId, AccountLoginResult::ServiceUnavailable);
        return;
    }

    service->registerCallback(shared_from_this());
    service->login(userId, remember, requestId);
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

void AccountViewModel::onDisplayNameUpdateFinished(const std::string& requestId, bool updated)
{
    fireNotification(&IAccountViewModelCallback::onDisplayNameUpdateFinished, requestId, updated);
}

void AccountViewModel::onAutoLoginEvent(ucf::service::AutoLoginEvent event)
{
    fireNotification(&IAccountViewModelCallback::onAutoLoginEvent, accountAutoLoginEvent(event));
}

void AccountViewModel::onLoginFinished(const std::string& requestId, ucf::service::LoginResult result)
{
    fireNotification(&IAccountViewModelCallback::onLoginFinished, requestId, accountLoginResult(result));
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
