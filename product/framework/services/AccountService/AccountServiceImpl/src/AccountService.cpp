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

void AccountService::readLastAccountId(AccountCompletion<std::optional<AccountId>> complete)
{
    mManager->readLastAccountId(std::move(complete));
}

void AccountService::signIn(SignInInput input, SignInCompletion complete)
{
    mManager->signIn(std::move(input), std::move(complete));
}

void AccountService::signInAsGuest(SignInCompletion complete)
{
    mManager->signInAsGuest(std::move(complete));
}

void AccountService::registerAccount(Registration input, AccountCompletion<Account> complete)
{
    mManager->registerAccount(std::move(input), std::move(complete));
}

void AccountService::signOut(AccountCompletion<std::monostate> complete)
{
    mManager->signOut(std::move(complete));
}

std::optional<AccountSession> AccountService::currentSession() const
{
    return mManager->currentSession();
}

std::optional<AccountAccessToken> AccountService::accessToken(const AccountId& accountId,
                                                            const SessionId& sessionId) const
{
    return mManager->accessToken(accountId, sessionId);
}

void AccountService::onAccountSessionStarted(const AccountSession& session)
{
    fireNotification(&IAccountServiceCallback::onAccountSessionStarted, session);
}

void AccountService::onAccountSessionEnded(const AccountSession& session, AccountSessionEndReason reason)
{
    fireNotification(&IAccountServiceCallback::onAccountSessionEnded, session, reason);
}

void AccountService::onAccountSessionSwitched(const AccountSession& previous, const AccountSession& current)
{
    fireNotification(&IAccountServiceCallback::onAccountSessionSwitched, previous, current);
}

} // namespace ucf::service
