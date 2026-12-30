#include "AccountService.h"

#include <utility>

#include <ucf/services/ClientInfoService/IClientInfoService.h>
#include <ucf/services/DataWarehouseService/IDataWarehouseService.h>

#include "AccountManager.h"

namespace ucf::service {
namespace impl {

std::shared_ptr<IAccountService> createAccountService(framework::ICoreFrameworkWPtr coreFramework)
{
    return std::make_shared<AccountService>(std::move(coreFramework));
}

} // namespace impl

AccountService::AccountService(framework::ICoreFrameworkWPtr coreFramework)
    : mCoreFramework(coreFramework)
    , mManager(std::make_shared<AccountManager>(std::move(coreFramework)))
{
}

std::string AccountService::getServiceName() const
{
    return "AccountService";
}

std::vector<ServiceDependency> AccountService::dependencies() const
{
    return {{std::type_index(typeid(IClientInfoService)), DependencyKind::Required},
            {std::type_index(typeid(IDataWarehouseService)), DependencyKind::Required}};
}

void AccountService::initService()
{
    const auto self = shared_from_this();
    mManager->setNotificationSink(self);
    if (const auto core = mCoreFramework.lock())
    {
        core->registerCallback(self);
    }
}

void AccountService::deinitService()
{
    mManager->stop();
    if (const auto core = mCoreFramework.lock())
    {
        core->unRegisterCallback(shared_from_this());
    }
}

void AccountService::onCoreFrameworkExit()
{
    mManager->stop();
}

void AccountService::restoreLastSession(UserDataOpenCompletion complete)
{
    mManager->restoreLastSession(std::move(complete));
}

void AccountService::enterGuest(UserDataOpenCompletion complete)
{
    mManager->enterGuest(std::move(complete));
}

void AccountService::signIn(std::string email, std::string password, RemoteSignInCompletion complete)
{
    mManager->signIn(std::move(email), std::move(password), std::move(complete));
}

void AccountService::registerAndSignIn(std::string email, std::string password, std::string displayName,
                                       RemoteSignInCompletion complete)
{
    mManager->registerAndSignIn(std::move(email), std::move(password), std::move(displayName), std::move(complete));
}

UserSessionCloseResult AccountService::closeUserSession()
{
    return mManager->closeUserSession();
}

std::optional<UserSession> AccountService::currentSession() const
{
    return mManager->currentSession();
}

void AccountService::onUserSessionOpened(const UserSession& session)
{
    fireNotification(&IAccountServiceCallback::onUserSessionOpened, session);
}

void AccountService::onUserSessionClosed(const UserSession& session)
{
    fireNotification(&IAccountServiceCallback::onUserSessionClosed, session);
}

} // namespace ucf::service
