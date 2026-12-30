#pragma once

#include <memory>

#include <ucf/CoreFramework/CoreFrameworkCallbackDefault.h>
#include <ucf/services/AccountService/AccountServiceCreator.h>
#include <ucf/services/AccountService/IAccountService.h>
#include <ucf/utilities/NotificationHelper/NotificationHelper.h>

#include "AccountNotificationSink.h"

namespace ucf::service {

class AccountManager;

class AccountService final
    : public IAccountService
    , public utilities::NotificationHelper<IAccountServiceCallback>
    , public framework::CoreFrameworkCallbackDefault
    , public IAccountNotificationSink
    , public std::enable_shared_from_this<AccountService>
{
public:
    explicit AccountService(framework::ICoreFrameworkWPtr coreFramework);
    std::string getServiceName() const override;
    std::vector<ServiceDependency> dependencies() const override;

    void restoreLastSession(UserDataOpenCompletion complete) override;
    void enterGuest(UserDataOpenCompletion complete) override;
    void signIn(std::string email, std::string password, RemoteSignInCompletion complete) override;
    void registerAndSignIn(std::string email, std::string password, std::string displayName,
                           RemoteSignInCompletion complete) override;
    UserSessionCloseResult closeUserSession() override;
    std::optional<UserSession> currentSession() const override;

private:
    void initService() override;
    void deinitService() override;
    void onCoreFrameworkExit() override;
    void onUserSessionOpened(const UserSession& session) override;
    void onUserSessionClosed(const UserSession& session) override;

    const framework::ICoreFrameworkWPtr mCoreFramework;
    const std::shared_ptr<AccountManager> mManager;
};

} // namespace ucf::service
