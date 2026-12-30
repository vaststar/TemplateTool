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

    void readLastAccountId(AccountCompletion<std::optional<AccountId>> complete) override;
    void signIn(SignInInput input, SignInCompletion complete) override;
    void signInAsGuest(SignInCompletion complete) override;
    void registerAccount(Registration input, AccountCompletion<Account> complete) override;
    void signOut(AccountCompletion<std::monostate> complete) override;
    std::optional<AccountSession> currentSession() const override;
    std::optional<AccountAccessToken> accessToken(const AccountId& accountId, const SessionId& sessionId) const override;

private:
    void initService() override;
    void deinitService() override;
    void onCoreFrameworkExit() override;
    void onAccountSessionStarted(const AccountSession& session) override;
    void onAccountSessionEnded(const AccountSession& session, AccountSessionEndReason reason) override;
    void onAccountSessionSwitched(const AccountSession& previous, const AccountSession& current) override;

    const framework::ICoreFrameworkWPtr mCoreFramework;
    const std::shared_ptr<AccountManager> mManager;
};

} // namespace ucf::service
