#pragma once

#include <memory>
#include <mutex>
#include <set>
#include <unordered_map>

#include <ucf/CoreFramework/ICoreFramework.h>
#include <ucf/services/AccountService/AccountTypes.h>

namespace ucf::service {

class AccountDBAccess;

class AccountModel final
{
public:
    explicit AccountModel(framework::ICoreFrameworkWPtr coreFramework);
    ~AccountModel();

    [[nodiscard]] AccountResult<std::optional<AccountId>> readLastAccountId() const;
    [[nodiscard]] AccountResult<AccountId> prepareGuest();
    [[nodiscard]] AccountResult<AccountId> prepareSavedSignIn(const AccountId& id);
    [[nodiscard]] AccountResult<AccountId> preparePasswordSignIn(Account account, AccountCredentials credentials);
    [[nodiscard]] AccountResult<AccountSession> activateAccount(const AccountId& id, const SessionId& sessionId,
                                                              const std::optional<AccountId>& previousId);
    [[nodiscard]] AccountResult<std::optional<std::string>> endAccount(const AccountId& id, AccountSessionEndReason reason);
    void renewCredentials(const AccountId& id, AccountCredentials credentials);

    [[nodiscard]] std::optional<AccountSession> session(const AccountId& id, const SessionId& sessionId) const;
    [[nodiscard]] std::optional<AccountAccessToken> accessToken(const AccountId& id) const;
    [[nodiscard]] std::optional<std::string> refreshToken(const AccountId& id) const;

private:
    struct AccountState
    {
        Account account;
        std::optional<std::string> dbId;
        std::optional<AccountCredentials> credentials;
        bool needsSave = false;
    };

    [[nodiscard]] std::optional<AccountState> findAccount(const AccountId& id) const;
    [[nodiscard]] AccountId cacheAccount(AccountState state);
    [[nodiscard]] std::optional<std::string> openDatabase(const AccountId& id, bool createIfMissing);
    [[nodiscard]] bool saveAccount(const AccountState& state) const;
    [[nodiscard]] bool clearStartupSelection(const AccountId& id) const;
    void releaseAccountDatabase(const AccountId& id, const std::string& dbId);
    void detachDatabase(const AccountId& id);

    mutable std::mutex mMutex;
    std::unordered_map<AccountId, AccountState> mAccounts;
    // Open, close, and retry database connections only on the account worker.
    std::set<std::string> mPendingDatabaseClosures;
    const std::unique_ptr<AccountDBAccess> mDatabase;
};

} // namespace ucf::service
