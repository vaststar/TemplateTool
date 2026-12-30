#pragma once

#include <ucf/services/AccountService/IAccountServiceCallback.h>
#include <ucf/services/ServiceDeclaration/IService.h>
#include <ucf/utilities/NotificationHelper/INotificationHelper.h>

namespace ucf::service {

class IAccountService : public IService, public virtual utilities::INotificationHelper<IAccountServiceCallback>
{
public:
    ~IAccountService() override = default;

    // Completions may run inline if dispatch fails, or on the account worker.
    // Core shutdown can discard work still in flight.
    virtual void readLastAccountId(AccountCompletion<std::optional<AccountId>> complete) = 0;
    virtual void signIn(SignInInput input, SignInCompletion complete) = 0;
    virtual void signInAsGuest(SignInCompletion complete) = 0;
    virtual void registerAccount(Registration input, AccountCompletion<Account> complete) = 0;
    virtual void signOut(AccountCompletion<std::monostate> complete) = 0;
    [[nodiscard]] virtual std::optional<AccountSession> currentSession() const = 0;
    [[nodiscard]] virtual std::optional<AccountAccessToken> accessToken(const AccountId& accountId,
                                                                      const SessionId& sessionId) const = 0;
};

} // namespace ucf::service
