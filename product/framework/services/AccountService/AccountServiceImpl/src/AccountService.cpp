#include "AccountService.h"

#include <utility>

#include <ucf/CoreFramework/ICoreFramework.h>
#include <ucf/services/ClientInfoService/IClientInfoService.h>

#include "AccountManager.h"

namespace ucf::service {

class AccountService::DataPrivate
{
public:
    explicit DataPrivate(framework::ICoreFrameworkWPtr coreFramework)
        : mCoreFrameworkWPtr(coreFramework)
        , mAccountManager(std::make_shared<AccountManager>(std::move(coreFramework)))
    {
    }

    const framework::ICoreFrameworkWPtr mCoreFrameworkWPtr;
    std::weak_ptr<IClientInfoService> mClientInfoService;
    const std::shared_ptr<AccountManager> mAccountManager;
};

namespace impl {

std::shared_ptr<IAccountService> createAccountService(framework::ICoreFrameworkWPtr coreFramework)
{
    return std::make_shared<AccountService>(std::move(coreFramework));
}

} // namespace impl

AccountService::AccountService(framework::ICoreFrameworkWPtr coreFramework)
    : mDataPrivate(std::make_unique<DataPrivate>(std::move(coreFramework)))
{
}

AccountService::~AccountService() = default;

std::string AccountService::getServiceName() const
{
    return "AccountService";
}

std::vector<ServiceDependency> AccountService::dependencies() const
{
    return {{std::type_index(typeid(IClientInfoService)), DependencyKind::Required}};
}

void AccountService::initService()
{
    const auto self = shared_from_this();
    mDataPrivate->mAccountManager->setAutoLoginNotificationSink(self);
    if (const auto coreFramework = mDataPrivate->mCoreFrameworkWPtr.lock())
    {
        coreFramework->registerCallback(self);
        mDataPrivate->mClientInfoService = coreFramework->getService<IClientInfoService>();
        if (const auto clientInfoService = mDataPrivate->mClientInfoService.lock())
        {
            clientInfoService->registerCallback(self);
        }
    }
}

void AccountService::deinitService()
{
    mDataPrivate->mAccountManager->stopAutoLoginWorker();
    if (const auto coreFramework = mDataPrivate->mCoreFrameworkWPtr.lock())
    {
        coreFramework->unRegisterCallback(shared_from_this());
    }
    if (const auto clientInfoService = mDataPrivate->mClientInfoService.lock())
    {
        clientInfoService->unRegisterCallback(shared_from_this());
    }
}

void AccountService::onCoreFrameworkExit()
{
    // Drain before the framework starts tearing down session consumers and storage.
    mDataPrivate->mAccountManager->stopAutoLoginWorker();
}

void AccountService::onSharedDatabaseReady(const std::string& sharedDbId)
{
    mDataPrivate->mAccountManager->bindSharedDatabase(sharedDbId);
}

std::vector<std::string> AccountService::listLocalProfiles() const
{
    return mDataPrivate->mAccountManager->listLocalProfiles();
}

std::optional<std::string> AccountService::createLocalProfile()
{
    return mDataPrivate->mAccountManager->createLocalProfile();
}

void AccountService::tryAutoLogin()
{
    mDataPrivate->mAccountManager->tryAutoLogin();
}

void AccountService::onAutoLoginEvent(AutoLoginEvent event)
{
    fireNotification(&IAccountServiceCallback::onAutoLoginEvent, event);
}

void AccountService::onAutoLoginSessionReady(const UserSession& session)
{
    fireNotification(&IAccountServiceCallback::onUserSessionReady, session);
}

LocalLoginResult AccountService::loginLocalProfile(const std::string& userId, bool remember)
{
    auto& manager = *mDataPrivate->mAccountManager;
    const auto transition = manager.tryBeginSessionTransition();
    if (!transition)
    {
        return LocalLoginResult::Failed;
    }

    const auto login = manager.loginLocalProfile(userId, remember);
    if (!login.session)
    {
        return LocalLoginResult::Failed;
    }

    fireNotification(&IAccountServiceCallback::onUserSessionReady, *login.session);
    return login.rememberSaved ? LocalLoginResult::SignedIn : LocalLoginResult::SignedInRememberFailed;
}

LogoutResult AccountService::logout()
{
    auto& manager = *mDataPrivate->mAccountManager;
    const auto transition = manager.tryBeginSessionTransition();
    if (!transition)
    {
        return LogoutResult::Busy;
    }

    const auto logout = manager.logout();
    if (logout.session)
    {
        fireNotification(&IAccountServiceCallback::onUserSessionEnded, *logout.session);
    }
    return logout.result;
}

std::optional<UserSession> AccountService::currentSession() const
{
    return mDataPrivate->mAccountManager->currentSession();
}

} // namespace ucf::service
