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

    // Known accounts sorted by user ID. Returns an empty list when none are available.
    [[nodiscard]] virtual std::vector<AccountInfo> listAccounts() const = 0;
    [[nodiscard]] virtual std::optional<AccountInfo> getAccount(const std::string& userId) const = 0;
    [[nodiscard]] virtual std::optional<std::string> createProfile(
        const std::optional<std::string>& displayName = std::nullopt) = 0;
    // Saves the current account's display name. An empty name clears it.
    // Subscribe to onDisplayNameUpdateFinished before calling.
    virtual void updateCurrentDisplayName(const std::optional<std::string>& displayName,
                                          const std::string& requestId) = 0;
    // Subscribe before calling after shared storage is ready. A request made
    // during an active attempt shares its events through terminal publication.
    // A candidate produces Started before the terminal event. A request
    // without a candidate produces only a terminal event. Rejections can report inline.
    virtual void tryAutoLogin() = 0;
    // Subscribe to onLoginFinished and supply a fresh request ID to match the result.
    // Rejections may be reported inline.
    virtual void login(const std::string& userId, bool remember, const std::string& requestId) = 0;
    [[nodiscard]] virtual LogoutResult logout() = 0;
    [[nodiscard]] virtual std::optional<UserSession> currentSession() const = 0;
};

} // namespace ucf::service
