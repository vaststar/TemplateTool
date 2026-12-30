#pragma once

#include <optional>

#include <ucf/services/AccountService/IAccountServiceCallback.h>
#include <ucf/services/ServiceDeclaration/IService.h>
#include <ucf/utilities/NotificationHelper/INotificationHelper.h>

namespace ucf::service {

class IAccountService : public IService, public virtual utilities::INotificationHelper<IAccountServiceCallback>
{
public:
    ~IAccountService() override = default;

    // Results are delivered to the caller. Completion can run inline or on the account worker.
    // Core shutdown may discard work still in flight.
    virtual void restoreLastSession(UserDataOpenCompletion complete) = 0;
    virtual void enterGuest(UserDataOpenCompletion complete) = 0;
    virtual void signIn(std::string email, std::string password, RemoteSignInCompletion complete) = 0;
    virtual void registerAndSignIn(std::string email, std::string password, std::string displayName,
                                   RemoteSignInCompletion complete) = 0;
    // Explicitly ends the current session. For remote users this also requests server logout.
    [[nodiscard]] virtual UserSessionCloseResult closeUserSession() = 0;
    [[nodiscard]] virtual std::optional<UserSession> currentSession() const = 0;
};

} // namespace ucf::service
