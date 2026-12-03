#pragma once

#include <optional>
#include <string>
#include <vector>

#include <ucf/services/AccountService/AccountTypes.h>
#include <ucf/services/AccountService/IAccountServiceCallback.h>
#include <ucf/services/ServiceDeclaration/IService.h>
#include <ucf/utilities/NotificationHelper/INotificationHelper.h>

namespace ucf::service {

class IAccountService : public IService, public virtual utilities::INotificationHelper<IAccountServiceCallback>
{
public:
    ~IAccountService() override = default;

    // Sorted profile IDs. Returns an empty list when none are available.
    [[nodiscard]] virtual std::vector<std::string> listLocalProfiles() const = 0;
    [[nodiscard]] virtual std::optional<std::string> createLocalProfile() = 0;
    // Subscribe before calling after shared storage is ready. A request made
    // during an active attempt shares its events through terminal publication.
    // A candidate produces Started before the terminal event. A request
    // without a candidate produces only a terminal event. Rejections can report inline.
    virtual void tryAutoLogin() = 0;
    [[nodiscard]] virtual LocalLoginResult loginLocalProfile(const std::string& userId, bool remember) = 0;
    [[nodiscard]] virtual LogoutResult logout() = 0;
    [[nodiscard]] virtual std::optional<UserSession> currentSession() const = 0;
};

} // namespace ucf::service
