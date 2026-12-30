#pragma once

#include <atomic>
#include <mutex>

#include <ucf/utilities/ThreadPoolUtils/ThreadPoolWrapper.h>

#include "AccountModel.h"
#include "Adapters/AccountAdapter.h"

namespace ucf::service {

class IAccountNotificationSink;

class AccountManager final : public std::enable_shared_from_this<AccountManager>
{
public:
    explicit AccountManager(framework::ICoreFrameworkWPtr coreFramework);

    void setNotificationSink(std::weak_ptr<IAccountNotificationSink> sink);
    void readLastAccountId(AccountCompletion<std::optional<AccountId>> complete);
    void signIn(SignInInput input, SignInCompletion complete);
    void signInAsGuest(SignInCompletion complete);
    void registerAccount(Registration input, AccountCompletion<Account> complete);
    void signOut(AccountCompletion<std::monostate> complete);
    [[nodiscard]] std::optional<AccountSession> currentSession() const;
    [[nodiscard]] std::optional<AccountAccessToken> accessToken(const AccountId& accountId,
                                                               const SessionId& sessionId) const;
    void stop();

private:
    struct ActiveSelection
    {
        AccountId accountId;
        SessionId sessionId;

        bool operator==(const ActiveSelection&) const = default;
    };

    using WorkerTask = std::function<void(AccountManager&)>;
    using CommandError = std::function<void(AccountError)>;

    bool post(WorkerTask task);
    void startCommand(WorkerTask task, CommandError onError);
    void finishCommand() noexcept;

    template <typename T>
    void finishCommand(const AccountCompletion<T>& complete, AccountResult<T> result) noexcept;

    void signInWithPassword(const PasswordSignIn& input, const SignInCompletion& complete);
    void signInWithSavedCredential(const SavedSignIn& input, const SignInCompletion& complete);
    [[nodiscard]] AccountResult<AccountSession> activate(AccountResult<AccountId> prepared);
    void refreshInBackground(ActiveSelection selection);
    void finishRefresh(const ActiveSelection& selection, adapter::AccountResult<adapter::AccountTokens> result);
    [[nodiscard]] AccountResult<std::monostate> endSession();
    void requestLogout(std::string refreshToken) const;
    void publishActivation(const std::optional<AccountSession>& previous, ActiveSelection selection,
                           const AccountSession& current);
    void publishSessionEnded(const AccountSession& session, AccountSessionEndReason reason);
    [[nodiscard]] std::optional<AccountSession> currentSessionLocked() const;

    const std::unique_ptr<AccountModel> mModel;
    const adapter::AccountAdapter mAdapter;
    mutable std::mutex mSessionMutex;
    std::optional<ActiveSelection> mActiveSelection;
    std::weak_ptr<IAccountNotificationSink> mSink;

    // Commands and authentication responses are serialized on the account worker.
    bool mCommandInProgress = false;
    std::atomic_bool mStopping{false};
    utilities::ThreadPoolWrapper mWorker;
};

} // namespace ucf::service
