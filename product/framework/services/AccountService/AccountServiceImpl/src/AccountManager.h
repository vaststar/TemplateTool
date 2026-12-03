#pragma once

#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include <ucf/CoreFramework/ICoreFramework.h>
#include <ucf/services/AccountService/AccountTypes.h>

namespace ucf::utilities {
class ThreadPoolWrapper;
}

namespace ucf::service {

class AccountModel;
class IAccountAutoLoginNotificationSink;

class AccountManager final : public std::enable_shared_from_this<AccountManager>
{
public:
    // Keep admission held until the service finishes publishing the state change.
    class SessionTransition
    {
    public:
        ~SessionTransition();
        SessionTransition(SessionTransition&& other) noexcept;
        SessionTransition(const SessionTransition&) = delete;
        SessionTransition& operator=(const SessionTransition&) = delete;
        explicit operator bool() const { return mModel != nullptr; }
        void release();

    private:
        friend class AccountManager;
        explicit SessionTransition(AccountModel* model) : mModel(model) {}
        AccountModel* mModel;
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

    void bindSharedDatabase(const std::string& dbId);
    void setAutoLoginNotificationSink(std::weak_ptr<IAccountAutoLoginNotificationSink> sink);
    void tryAutoLogin();
    void stopAutoLoginWorker();
    [[nodiscard]] SessionTransition tryBeginSessionTransition();
    [[nodiscard]] std::vector<std::string> listLocalProfiles() const;
    [[nodiscard]] std::optional<std::string> createLocalProfile() const;
    // Keep a successful SessionTransition alive during the operation and notification.
    [[nodiscard]] LocalLoginAttempt loginLocalProfile(const std::string& userId, bool remember);
    [[nodiscard]] LogoutAttempt logout();
    [[nodiscard]] std::optional<UserSession> currentSession() const;

private:
    struct AutoLoginCandidate
    {
        AutoLoginEvent result;
        std::optional<std::string> userId;
    };

    void runAutoLogin(SessionTransition& transition, const std::shared_ptr<IAccountAutoLoginNotificationSink>& sink);
    void publishAutoLoginResult(AutoLoginEvent result, const std::shared_ptr<IAccountAutoLoginNotificationSink>& sink);
    [[nodiscard]] AutoLoginCandidate readAutoLoginCandidate() const;
    [[nodiscard]] std::optional<UserSession> completeAutoLogin(const std::string& userId);
    [[nodiscard]] std::optional<UserSession> establishSession(
        const std::function<std::optional<UserSession>()>& authorizeAndOpen);
    [[nodiscard]] bool verifyAutoLogin(const std::string& userId) const;

    const std::unique_ptr<AccountModel> mAccountModel;
    std::mutex mAutoLoginMutex;
    std::weak_ptr<IAccountAutoLoginNotificationSink> mAutoLoginNotificationSink;
    bool mAcceptingAutoLogin = true;
    bool mAutoLoginInFlight = false;
    const std::unique_ptr<utilities::ThreadPoolWrapper> mAutoLoginWorker;
};

} // namespace ucf::service
