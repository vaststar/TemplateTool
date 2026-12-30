#include "AccountModel.h"

#include <ucf/utilities/LoggerUtils/LoggerExport.h>

#include "AccountDBAccess.h"

namespace ucf::service {
namespace {

bool databaseClosed(DbCloseResult result)
{
    return result == DbCloseResult::Closed || result == DbCloseResult::AlreadyClosed;
}

void logStorageFailure(const char* message)
{
    UCF_LOG_WARN("AccountService", message, utilities::kAppLoggerName);
}

} // namespace

AccountModel::AccountModel(framework::ICoreFrameworkWPtr coreFramework)
    : mDatabase(std::make_unique<AccountDBAccess>(std::move(coreFramework)))
{
}

AccountModel::~AccountModel() = default;

AccountResult<std::optional<AccountId>> AccountModel::readLastAccountId() const
{
    return mDatabase->readLastAccountId();
}

AccountResult<AccountId> AccountModel::prepareGuest()
{
    Account guest{AccountId{GuestAccountId}, AccountKind::Guest, {}};
    auto dbId = openDatabase(guest.id, true);
    if (!dbId)
    {
        return AccountError::LocalDataUnavailable;
    }
    const auto existing = mDatabase->readAccount(*dbId);
    const auto* record = std::get_if<std::optional<StoredAccount>>(&existing);
    if (record && (!*record || ((*record)->account.id == guest.id && !(*record)->refreshToken)))
    {
        return cacheAccount({*record ? (*record)->account : std::move(guest), std::move(dbId), std::nullopt, !*record});
    }
    releaseAccountDatabase(guest.id, *dbId);
    return AccountError::LocalDataUnavailable;
}

AccountResult<AccountId> AccountModel::prepareSavedSignIn(const AccountId& id)
{
    auto dbId = openDatabase(id, false);
    if (!dbId)
    {
        return AccountError::LocalDataUnavailable;
    }
    auto existing = mDatabase->readAccount(*dbId);
    const auto* record = std::get_if<std::optional<StoredAccount>>(&existing);
    if (!record || !*record || (*record)->account.id != id)
    {
        releaseAccountDatabase(id, *dbId);
        return AccountError::LocalDataUnavailable;
    }
    if (!(*record)->refreshToken)
    {
        releaseAccountDatabase(id, *dbId);
        if (!clearStartupSelection(id))
        {
            logStorageFailure("Could not clear the startup account");
        }
        return AccountError::SignInRequired;
    }
    return cacheAccount({(*record)->account, std::move(dbId),
                         AccountCredentials{*(*record)->refreshToken, std::nullopt}});
}

AccountResult<AccountId> AccountModel::preparePasswordSignIn(Account account, AccountCredentials credentials)
{
    auto dbId = openDatabase(account.id, true);
    if (!dbId)
    {
        return AccountError::LocalDataUnavailable;
    }
    return cacheAccount({std::move(account), std::move(dbId), std::move(credentials), true});
}

AccountResult<AccountSession> AccountModel::activateAccount(const AccountId& id, const SessionId& sessionId,
                                                           const std::optional<AccountId>& previousId)
{
    const auto candidate = findAccount(id);
    if (!candidate || !candidate->dbId)
    {
        return AccountError::LocalDataUnavailable;
    }
    if (candidate->needsSave && !saveAccount(*candidate))
    {
        releaseAccountDatabase(id, *candidate->dbId);
        return AccountError::LocalDataUnavailable;
    }

    const auto previous = previousId ? findAccount(*previousId) : std::nullopt;
    if (previous && previous->dbId)
    {
        const auto closed = mDatabase->closeAccountDatabase(*previous->dbId);
        if (!databaseClosed(closed))
        {
            releaseAccountDatabase(id, *candidate->dbId);
            return closed == DbCloseResult::Busy ? AccountError::Busy : AccountError::LocalDataUnavailable;
        }
    }

    const auto last = readLastAccountId();
    const auto* lastId = std::get_if<std::optional<AccountId>>(&last);
    if (!lastId || (*lastId != id && !mDatabase->saveLastAccountId(id)))
    {
        releaseAccountDatabase(id, *candidate->dbId);
        if (previous && previous->dbId && !openDatabase(previous->account.id, false))
        {
            detachDatabase(previous->account.id);
        }
        return AccountError::LocalDataUnavailable;
    }

    if (previous)
    {
        detachDatabase(previous->account.id);
    }
    {
        std::scoped_lock lock(mMutex);
        mAccounts.at(id).needsSave = false;
    }
    return AccountSession{candidate->account, sessionId, *candidate->dbId};
}

AccountResult<std::optional<std::string>> AccountModel::endAccount(const AccountId& id, AccountSessionEndReason reason)
{
    auto state = findAccount(id);
    if (!state || !state->dbId)
    {
        return AccountError::NoSession;
    }
    const bool rejected = reason == AccountSessionEndReason::CredentialsRejected;
    std::optional<std::string> refresh;
    if (state->credentials)
    {
        refresh = std::move(state->credentials->refreshToken);
        state->credentials.reset();
        if (!saveAccount(*state))
        {
            if (!rejected)
            {
                return AccountError::LocalDataUnavailable;
            }
            logStorageFailure("Could not clear a rejected credential in the account database");
        }
    }

    if (!clearStartupSelection(id))
    {
        if (state->account.kind == AccountKind::Guest)
        {
            return AccountError::LocalDataUnavailable;
        }
        logStorageFailure("Could not clear the startup account");
    }
    {
        std::scoped_lock lock(mMutex);
        mAccounts.at(id).credentials.reset();
    }
    releaseAccountDatabase(id, *state->dbId);
    return refresh;
}

void AccountModel::renewCredentials(const AccountId& id, AccountCredentials credentials)
{
    auto state = findAccount(id);
    if (!state || !state->dbId)
    {
        return;
    }
    state->credentials = std::move(credentials);
    if (!saveAccount(*state))
    {
        logStorageFailure("Could not persist the renewed account credential");
    }
    std::scoped_lock lock(mMutex);
    mAccounts.at(id).credentials = std::move(state->credentials);
}

std::optional<AccountSession> AccountModel::session(const AccountId& id, const SessionId& sessionId) const
{
    std::scoped_lock lock(mMutex);
    const auto account = mAccounts.find(id);
    if (account == mAccounts.end() || !account->second.dbId)
    {
        return std::nullopt;
    }
    return AccountSession{account->second.account, sessionId, *account->second.dbId};
}

std::optional<AccountAccessToken> AccountModel::accessToken(const AccountId& id) const
{
    std::scoped_lock lock(mMutex);
    const auto account = mAccounts.find(id);
    if (account == mAccounts.end() || !account->second.credentials)
    {
        return std::nullopt;
    }
    const auto& token = account->second.credentials->accessToken;
    return token && token->expiresAt > std::chrono::steady_clock::now() ? token : std::nullopt;
}

std::optional<std::string> AccountModel::refreshToken(const AccountId& id) const
{
    std::scoped_lock lock(mMutex);
    const auto account = mAccounts.find(id);
    return account != mAccounts.end() && account->second.credentials
        ? std::optional{account->second.credentials->refreshToken} : std::nullopt;
}

std::optional<AccountModel::AccountState> AccountModel::findAccount(const AccountId& id) const
{
    std::scoped_lock lock(mMutex);
    const auto account = mAccounts.find(id);
    return account == mAccounts.end() ? std::nullopt : std::optional{account->second};
}

AccountId AccountModel::cacheAccount(AccountState state)
{
    auto id = state.account.id;
    std::scoped_lock lock(mMutex);
    mAccounts.insert_or_assign(id, std::move(state));
    return id;
}

std::optional<std::string> AccountModel::openDatabase(const AccountId& id, bool createIfMissing)
{
    std::erase_if(mPendingDatabaseClosures, [this](const auto& pending) {
        return databaseClosed(mDatabase->closeAccountDatabase(pending));
    });
    auto dbId = mDatabase->openAccountDatabase(id, createIfMissing);
    if (dbId)
    {
        mPendingDatabaseClosures.erase(*dbId);
    }
    return dbId;
}

bool AccountModel::saveAccount(const AccountState& state) const
{
    return state.dbId && mDatabase->saveAccount(*state.dbId, {state.account,
        state.credentials ? std::optional{state.credentials->refreshToken} : std::nullopt});
}

bool AccountModel::clearStartupSelection(const AccountId& id) const
{
    const auto last = readLastAccountId();
    const auto* selected = std::get_if<std::optional<AccountId>>(&last);
    return selected && (*selected != id || mDatabase->saveLastAccountId(std::nullopt));
}

void AccountModel::releaseAccountDatabase(const AccountId& id, const std::string& dbId)
{
    if (databaseClosed(mDatabase->closeAccountDatabase(dbId)))
    {
        mPendingDatabaseClosures.erase(dbId);
    }
    else
    {
        mPendingDatabaseClosures.insert(dbId);
    }
    detachDatabase(id);
}

void AccountModel::detachDatabase(const AccountId& id)
{
    std::scoped_lock lock(mMutex);
    if (auto account = mAccounts.find(id); account != mAccounts.end())
    {
        account->second.dbId.reset();
    }
}

} // namespace ucf::service
