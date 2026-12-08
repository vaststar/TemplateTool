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
    mDataPrivate->mAccountManager->setNotificationSink(self);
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
    mDataPrivate->mAccountManager->stopLoginWorker();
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
    mDataPrivate->mAccountManager->stopLoginWorker();
}

void AccountService::onSharedDatabaseReady(const std::string& sharedDbId)
{
    mDataPrivate->mAccountManager->bindSharedDatabase(sharedDbId);
}

std::vector<AccountInfo> AccountService::listAccounts() const
{
    return mDataPrivate->mAccountManager->listAccounts();
}

std::optional<AccountInfo> AccountService::getAccount(const std::string& userId) const
{
    return mDataPrivate->mAccountManager->getAccount(userId);
}

std::optional<std::string> AccountService::createProfile(const std::optional<std::string>& displayName)
{
    return mDataPrivate->mAccountManager->createProfile(displayName);
}

void AccountService::updateCurrentDisplayName(
    const std::optional<std::string>& displayName, const std::string& requestId)
{
    mDataPrivate->mAccountManager->updateCurrentDisplayName(displayName, requestId);
}

void AccountService::tryAutoLogin()
{
    mDataPrivate->mAccountManager->tryAutoLogin();
}

void AccountService::onAutoLoginEvent(AutoLoginEvent event)
{
    fireNotification(&IAccountServiceCallback::onAutoLoginEvent, event);
}

void AccountService::onUserSessionReady(const UserSession& session)
{
    fireNotification(&IAccountServiceCallback::onUserSessionReady, session);
}

void AccountService::onUserSessionEnded(const UserSession& session)
{
    fireNotification(&IAccountServiceCallback::onUserSessionEnded, session);
}

void AccountService::onDisplayNameUpdateFinished(const std::string& requestId, bool updated)
{
    fireNotification(&IAccountServiceCallback::onDisplayNameUpdateFinished, requestId, updated);
}

void AccountService::onLoginFinished(const std::string& requestId, LoginResult result)
{
    fireNotification(&IAccountServiceCallback::onLoginFinished, requestId, result);
}

void AccountService::login(const std::string& userId, bool remember, const std::string& requestId)
{
    mDataPrivate->mAccountManager->login(userId, remember, requestId);
}

LogoutResult AccountService::logout()
{
    return mDataPrivate->mAccountManager->logout();
}

std::optional<UserSession> AccountService::currentSession() const
{
    return mDataPrivate->mAccountManager->currentSession();
}

} // namespace ucf::service
