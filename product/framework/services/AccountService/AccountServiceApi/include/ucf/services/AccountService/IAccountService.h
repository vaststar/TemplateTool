#pragma once

#include <optional>
#include <string>

#include <ucf/services/AccountService/AccountTypes.h>
#include <ucf/services/AccountService/IAccountServiceCallback.h>
#include <ucf/services/ServiceDeclaration/IService.h>
#include <ucf/utilities/NotificationHelper/INotificationHelper.h>

namespace ucf::service {

class IAccountService : public IService, public virtual utilities::INotificationHelper<IAccountServiceCallback>
{
public:
    ~IAccountService() override = default;

    [[nodiscard]] virtual std::optional<std::string> createLocalProfile() = 0;
    [[nodiscard]] virtual LocalLoginResult loginLocalProfile(const std::string& userId, bool remember) = 0;
    [[nodiscard]] virtual LogoutResult logout() = 0;
    [[nodiscard]] virtual std::optional<UserSession> currentSession() const = 0;
};

} // namespace ucf::service
