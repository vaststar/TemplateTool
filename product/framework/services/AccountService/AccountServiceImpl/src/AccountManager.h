#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>

#include <ucf/CoreFramework/ICoreFramework.h>
#include <ucf/services/AccountService/AccountTypes.h>

namespace ucf::service {

class AccountModel;

class AccountManager final
{
public:
    // Keep admission held until the service finishes publishing the state change.
    class SessionTransition
    {
    public:
        ~SessionTransition();
        SessionTransition(const SessionTransition&) = delete;
        SessionTransition& operator=(const SessionTransition&) = delete;
        explicit operator bool() const { return mModel != nullptr; }

    private:
        friend class AccountManager;
        explicit SessionTransition(AccountModel* model) : mModel(model) {}
        AccountModel* const mModel;
    };

    struct LocalLoginAttempt
    {
        std::optional<UserSession> session;
        bool rememberSaved = false;
    };

    struct LogoutAttempt
    {
        LogoutResult result;
        std::optional<UserSession> session;
    };

    explicit AccountManager(framework::ICoreFrameworkWPtr coreFramework);
    ~AccountManager();
    AccountManager(const AccountManager&) = delete;
    AccountManager& operator=(const AccountManager&) = delete;

    AccountModel& getAccountModel();
    [[nodiscard]] SessionTransition tryBeginSessionTransition();
    [[nodiscard]] std::optional<std::string> createLocalProfile() const;
    // Keep a successful SessionTransition alive during the operation and notification.
    [[nodiscard]] LocalLoginAttempt loginLocalProfile(const std::string& userId, bool remember);
    [[nodiscard]] std::optional<UserSession> restoreSession();
    [[nodiscard]] LogoutAttempt logout();
    [[nodiscard]] std::optional<UserSession> currentSession() const;

private:
    [[nodiscard]] std::optional<UserSession> establishSession(
        const std::function<std::optional<UserSession>()>& authorizeAndOpen);
    [[nodiscard]] bool verifyAutoLogin(const std::string& userId) const;

    const std::unique_ptr<AccountModel> mAccountModel;
};

} // namespace ucf::service
