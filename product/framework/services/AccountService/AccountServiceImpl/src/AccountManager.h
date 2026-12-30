#pragma once

#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>

#include <ucf/CoreFramework/ICoreFramework.h>
#include <ucf/services/AccountService/AccountTypes.h>
#include <ucf/utilities/ThreadPoolUtils/ThreadPoolWrapper.h>

#include "AccountModel.h"
#include "RemoteAuthSession.h"

namespace ucf::service {

class IAccountNotificationSink;

class AccountManager final : public std::enable_shared_from_this<AccountManager>
{
public:
    explicit AccountManager(framework::ICoreFrameworkWPtr coreFramework);
    ~AccountManager();

    void setNotificationSink(std::weak_ptr<IAccountNotificationSink> sink);
    void restoreLastSession(UserDataOpenCompletion complete);
    void enterGuest(UserDataOpenCompletion complete);
    void signIn(std::string email, std::string password, RemoteSignInCompletion complete);
    void registerAndSignIn(std::string email, std::string password, std::string displayName, RemoteSignInCompletion complete);
    [[nodiscard]] UserSessionCloseResult closeUserSession();
    [[nodiscard]] std::optional<UserSession> currentSession() const;
    void stop();

private:
    enum class OpenOperation { Restore, EnterGuest };

    void requestOpen(OpenOperation operation, UserDataOpenCompletion complete);
    void runOpen(OpenOperation operation, const UserDataOpenCompletion& complete);
    void startRestore(const UserDataOpenCompletion& complete);
    void postRestoreResult(const UserDataOpenCompletion& complete, const RestoreTarget& target,
                           RemoteRestoreOutcome outcome) noexcept;
    void finishRestore(const UserDataOpenCompletion& complete, const RestoreTarget& target, RemoteRestoreOutcome outcome);
    void completeOpen(const UserDataOpenCompletion& complete, AccountModel::OpenResult opened) noexcept;

    void requestRemoteSignIn(std::string email, std::string password,
                             std::optional<std::string> registrationName, RemoteSignInCompletion complete);
    [[nodiscard]] bool isRemoteSignInActive(std::uint64_t operation) const;
    void postRemoteSignInResult(std::uint64_t operation, const RemoteSignInCompletion& complete,
                                RemoteSignInOutcome outcome) noexcept;
    void finishRemoteSignIn(std::uint64_t operation, const RemoteSignInCompletion& complete, RemoteSignInOutcome outcome);
    [[nodiscard]] RemoteSignInResult activateRemoteSignIn(RemoteSignInOutcome& outcome);
    void rememberRemoteSession(const UserDataId& dataId, const adapter::RemoteRefreshToken& token) noexcept;

    const std::unique_ptr<AccountModel> mAccountModel;
    const std::unique_ptr<RemoteAuthSession> mRemoteAuthSession;
    mutable std::mutex mMutex;
    std::optional<UserSession> mSession;
    std::weak_ptr<IAccountNotificationSink> mSink;
    std::optional<std::uint64_t> mRemoteOperation;
    std::uint64_t mNextRemoteOperation = 0;
    bool mBusy = false;
    bool mStopping = false;
    utilities::ThreadPoolWrapper mWorker;
};

} // namespace ucf::service
