#pragma once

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
class IAccountNotificationSink;

class AccountManager final : public std::enable_shared_from_this<AccountManager>
{
public:
    explicit AccountManager(framework::ICoreFrameworkWPtr coreFramework);
    ~AccountManager();
    AccountManager(const AccountManager&) = delete;
    AccountManager& operator=(const AccountManager&) = delete;

    void bindSharedDatabase(const std::string& dbId);
    void setNotificationSink(std::weak_ptr<IAccountNotificationSink> sink);
    void updateCurrentDisplayName(const std::optional<std::string>& displayName,
                                  const std::string& requestId);
    void tryAutoLogin();
    void stopLoginWorker();
    [[nodiscard]] std::vector<AccountInfo> listAccounts() const;
    [[nodiscard]] std::optional<AccountInfo> getAccount(const std::string& userId) const;
    [[nodiscard]] std::optional<std::string> createProfile(const std::optional<std::string>& displayName) const;
    void login(const std::string& userId, bool remember, const std::string& requestId);
    [[nodiscard]] LogoutResult logout();
    [[nodiscard]] std::optional<UserSession> currentSession() const;

private:
    // Keep admission held through session ready and ended notifications.
    class SessionOperationGuard
    {
    public:
        ~SessionOperationGuard();
        SessionOperationGuard(SessionOperationGuard&& other) noexcept;
        SessionOperationGuard(const SessionOperationGuard&) = delete;
        SessionOperationGuard& operator=(const SessionOperationGuard&) = delete;
        explicit operator bool() const { return mManager != nullptr; }
        void release();

    private:
        friend class AccountManager;
        explicit SessionOperationGuard(AccountManager* manager) : mManager(manager) {}
        AccountManager* mManager;
    };

    struct LoginAttempt
    {
        LoginResult result = LoginResult::Failed;
        std::optional<UserSession> session;
    };

    [[nodiscard]] SessionOperationGuard tryBeginSessionOperation();
    void endSessionOperation();
    void activateSession(const UserSession& session);
    void removeCurrentSession(const std::string& userId);

    [[nodiscard]] std::shared_ptr<IAccountNotificationSink> notificationSink();
    static void publishSessionReady(const UserSession& session, const std::shared_ptr<IAccountNotificationSink>& sink);
    void runAutoLogin(SessionOperationGuard& guard, const std::shared_ptr<IAccountNotificationSink>& sink);
    void runManualLogin(const std::string& userId, bool remember, const std::string& requestId,
                        SessionOperationGuard& guard, const std::shared_ptr<IAccountNotificationSink>& sink);
    void publishAutoLoginResult(AutoLoginEvent result, const std::shared_ptr<IAccountNotificationSink>& sink);
    // Manual sign-in supplies a remember preference. Restoring a session leaves it unchanged.
    [[nodiscard]] LoginAttempt signIn(const std::string& userId, std::optional<bool> remember);
    [[nodiscard]] bool verifyAutoLogin(const std::string& userId) const;

    const std::unique_ptr<AccountModel> mAccountModel;
    mutable std::mutex mSessionMutex;
    bool mSessionOperationInProgress = false;
    std::optional<std::string> mCurrentUserId;
    std::mutex mLoginMutex;
    std::weak_ptr<IAccountNotificationSink> mNotificationSink;
    bool mAcceptingLogin = true;
    bool mAutoLoginInFlight = false;
    const std::unique_ptr<utilities::ThreadPoolWrapper> mLoginWorker;
};

} // namespace ucf::service
