#include "AccountManager.h"

#include <utility>

#include <ucf/services/DataWarehouseService/IDataWarehouseService.h>
#include <ucf/utilities/LoggerUtils/LoggerExport.h>

#include "AccountNotificationSink.h"

namespace ucf::service {
namespace {

template <typename Result>
void deliver(const std::function<void(Result)>& complete, Result result) noexcept
{
    if (complete)
    {
        try { complete(result); } catch (...) {}
    }
}

} // namespace

AccountManager::AccountManager(framework::ICoreFrameworkWPtr coreFramework)
    : mAccountModel(std::make_unique<AccountModel>(coreFramework))
    , mRemoteAuthSession(std::make_unique<RemoteAuthSession>(std::move(coreFramework)))
    , mWorker(1, "AccountUserData")
{
}

AccountManager::~AccountManager() = default;

void AccountManager::setNotificationSink(std::weak_ptr<IAccountNotificationSink> sink)
{
    std::scoped_lock lock(mMutex);
    mSink = std::move(sink);
}

void AccountManager::restoreLastSession(UserDataOpenCompletion complete)
{
    requestOpen(OpenOperation::Restore, std::move(complete));
}

void AccountManager::enterGuest(UserDataOpenCompletion complete)
{
    requestOpen(OpenOperation::EnterGuest, std::move(complete));
}

void AccountManager::signIn(std::string email, std::string password, RemoteSignInCompletion complete)
{
    requestRemoteSignIn(std::move(email), std::move(password), std::nullopt, std::move(complete));
}

void AccountManager::registerAndSignIn(std::string email, std::string password, std::string displayName,
                                       RemoteSignInCompletion complete)
{
    requestRemoteSignIn(std::move(email), std::move(password), std::move(displayName), std::move(complete));
}

void AccountManager::requestRemoteSignIn(std::string email, std::string password,
                                         std::optional<std::string> registrationName, RemoteSignInCompletion complete)
{
    std::optional<std::uint64_t> operation;
    auto rejected = RemoteSignInResult::Failed;
    {
        std::scoped_lock lock(mMutex);
        if (mBusy)
        {
            rejected = RemoteSignInResult::Busy;
        }
        else if (mSession && mSession->remoteAccount)
        {
            rejected = RemoteSignInResult::AlreadySignedIn;
        }
        else if (!mStopping)
        {
            operation = ++mNextRemoteOperation;
            mRemoteOperation = operation;
            mBusy = true;
        }
    }
    if (!operation)
    {
        deliver(complete, rejected);
        return;
    }

    const auto weak = weak_from_this();
    const auto active = [weak, operation = *operation] {
        const auto self = weak.lock();
        return self && self->isRemoteSignInActive(operation);
    };
    const auto authenticated = [weak, operation = *operation, complete = std::move(complete)](RemoteSignInOutcome outcome) {
        if (const auto self = weak.lock())
        {
            self->postRemoteSignInResult(operation, complete, std::move(outcome));
        }
    };
    try
    {
        mRemoteAuthSession->authenticate(std::move(email), std::move(password), std::move(registrationName),
                                         active, authenticated);
    }
    catch (...)
    {
        authenticated({RemoteSignInResult::Failed});
    }
}

bool AccountManager::isRemoteSignInActive(std::uint64_t operation) const
{
    std::scoped_lock lock(mMutex);
    return !mStopping && mRemoteOperation == operation;
}

void AccountManager::postRemoteSignInResult(std::uint64_t operation, const RemoteSignInCompletion& complete,
                                            RemoteSignInOutcome outcome) noexcept
{
    const bool registered = outcome.registered;
    {
        std::scoped_lock lock(mMutex);
        if (mStopping || mRemoteOperation != operation)
        {
            return;
        }
        try
        {
            if (mWorker.submit([self = shared_from_this(), operation, complete, outcome = std::move(outcome)]() mutable {
                    self->finishRemoteSignIn(operation, complete, std::move(outcome));
                }))
            {
                return;
            }
        }
        catch (...)
        {
            // The worker did not accept the completion.
        }
        mRemoteOperation.reset();
        mBusy = false;
    }
    deliver(complete, registered ? RemoteSignInResult::RegisteredSignInRequired : RemoteSignInResult::Failed);
}

void AccountManager::finishRemoteSignIn(std::uint64_t operation, const RemoteSignInCompletion& complete,
                                        RemoteSignInOutcome outcome)
{
    if (!isRemoteSignInActive(operation))
    {
        return;
    }
    auto result = RemoteSignInResult::Failed;
    try
    {
        result = activateRemoteSignIn(outcome);
    }
    catch (...)
    {
        // The existing session stays active when preparation fails.
    }
    if (outcome.registered && result != RemoteSignInResult::SignedIn)
    {
        result = RemoteSignInResult::RegisteredSignInRequired;
    }

    {
        std::scoped_lock lock(mMutex);
        mRemoteOperation.reset();
        mBusy = false;
        if (mStopping)
        {
            return;
        }
    }
    deliver(complete, result);
}

RemoteSignInResult AccountManager::activateRemoteSignIn(RemoteSignInOutcome& outcome)
{
    if (const auto* error = std::get_if<RemoteSignInResult>(&outcome.result))
    {
        return *error;
    }
    auto& login = std::get<adapter::RemoteAccountLogin>(outcome.result);
    RemoteAccountIdentity identity{std::move(login.user.userId), std::move(login.user.displayName)};
    auto prepared = mAccountModel->prepareRemoteUserData(identity);
    auto* session = std::get_if<UserSession>(&prepared);
    if (!session)
    {
        return RemoteSignInResult::LocalDataUnavailable;
    }

    const auto previous = currentSession();
    if (previous && previous->dbId == session->dbId)
    {
        return RemoteSignInResult::LocalDataUnavailable;
    }

    session->remoteAccount = std::move(identity);
    session->remoteOnline = true;
    const UserSession published = *session;
    if (previous)
    {
        const auto closed = mAccountModel->closeUserSession(*previous);
        if (closed == DbCloseResult::Busy || closed == DbCloseResult::Failed)
        {
            static_cast<void>(mAccountModel->closeUserSession(*session));
            return closed == DbCloseResult::Busy ? RemoteSignInResult::Busy : RemoteSignInResult::LocalDataUnavailable;
        }
    }

    rememberRemoteSession(published.userDataId, login.tokens.refreshToken);
    std::shared_ptr<IAccountNotificationSink> sink;
    {
        std::scoped_lock lock(mMutex);
        mRemoteAuthSession->activate(std::move(login.tokens));
        mSession = std::move(*session);
        sink = mSink.lock();
    }
    if (sink)
    {
        if (previous)
        {
            try { sink->onUserSessionClosed(*previous); } catch (...) {}
        }
        try { sink->onUserSessionOpened(published); } catch (...) {}
    }
    return RemoteSignInResult::SignedIn;
}

void AccountManager::requestOpen(OpenOperation operation, UserDataOpenCompletion complete)
{
    auto result = UserDataOpenResult::Failed;
    {
        std::scoped_lock lock(mMutex);
        if (mBusy)
        {
            result = UserDataOpenResult::Busy;
        }
        else if (!mStopping && mSession)
        {
            result = UserDataOpenResult::Opened;
        }
        else if (!mStopping)
        {
            mBusy = true;
            try
            {
                if (mWorker.submit([self = shared_from_this(), operation, complete] {
                        self->runOpen(operation, complete);
                    }))
                {
                    return;
                }
            }
            catch (...)
            {
                // The worker did not accept the operation.
            }
            mBusy = false;
        }
    }
    deliver(complete, result);
}

void AccountManager::runOpen(OpenOperation operation, const UserDataOpenCompletion& complete)
{
    try
    {
        if (operation == OpenOperation::Restore)
        {
            startRestore(complete);
            return;
        }
        completeOpen(complete, mAccountModel->enterGuest());
    }
    catch (...)
    {
        completeOpen(complete, UserDataOpenResult::Failed);
    }
}

void AccountManager::startRestore(const UserDataOpenCompletion& complete)
{
    auto last = mAccountModel->lastSession();
    if (const auto* result = std::get_if<UserDataOpenResult>(&last))
    {
        completeOpen(complete, *result);
        return;
    }
    auto target = std::get<RestoreTarget>(std::move(last));
    if (!target.remoteAccount)
    {
        completeOpen(complete, mAccountModel->openSavedSession(target));
        return;
    }

    auto credential = std::move(*target.credential);
    target.credential.reset();
    mRemoteAuthSession->refresh({std::move(credential.token), std::move(credential.gatewayOrigin)},
        [weak = weak_from_this(), complete, target = std::move(target)](RemoteRestoreOutcome outcome) {
            if (const auto self = weak.lock())
            {
                self->postRestoreResult(complete, target, std::move(outcome));
            }
        });
}

void AccountManager::postRestoreResult(const UserDataOpenCompletion& complete,
                                       const RestoreTarget& target, RemoteRestoreOutcome outcome) noexcept
{
    try
    {
        std::scoped_lock lock(mMutex);
        if (mStopping)
        {
            return;
        }
        if (mWorker.submit([self = shared_from_this(), complete, target, outcome = std::move(outcome)]() mutable {
                self->finishRestore(complete, target, std::move(outcome));
            }))
        {
            return;
        }
    }
    catch (...)
    {
    }
    completeOpen(complete, UserDataOpenResult::Failed);
}

void AccountManager::finishRestore(const UserDataOpenCompletion& complete,
                                   const RestoreTarget& target, RemoteRestoreOutcome outcome)
{
    {
        std::scoped_lock lock(mMutex);
        if (mStopping)
        {
            return;
        }
    }

    try
    {
        if (const auto* error = std::get_if<UserDataOpenResult>(&outcome))
        {
            if (*error == UserDataOpenResult::SignInRequired)
            {
                static_cast<void>(mAccountModel->saveLastSession({}));
            }
            completeOpen(complete, *error);
            return;
        }

        if (auto* tokens = std::get_if<adapter::RemoteAccountTokens>(&outcome))
        {
            rememberRemoteSession(target.dataId, tokens->refreshToken);
        }

        auto opened = mAccountModel->openSavedSession(target);
        if (auto* session = std::get_if<UserSession>(&opened))
        {
            if (auto* tokens = std::get_if<adapter::RemoteAccountTokens>(&outcome))
            {
                session->remoteOnline = true;
                mRemoteAuthSession->activate(std::move(*tokens));
            }
            else
            {
                mRemoteAuthSession->activateOffline(std::get<adapter::RemoteRefreshToken>(std::move(outcome)));
            }
        }
        completeOpen(complete, std::move(opened));
    }
    catch (...)
    {
        completeOpen(complete, UserDataOpenResult::Failed);
    }
}

void AccountManager::completeOpen(const UserDataOpenCompletion& complete,
                                  AccountModel::OpenResult opened) noexcept
{
    auto result = UserDataOpenResult::Opened;
    if (const auto* error = std::get_if<UserDataOpenResult>(&opened))
    {
        result = *error;
    }
    else
    {
        const auto& session = std::get<UserSession>(opened);
        try
        {
            std::shared_ptr<IAccountNotificationSink> sink;
            {
                std::scoped_lock lock(mMutex);
                mSession = session;
                sink = mSink.lock();
            }
            if (sink)
            {
                try { sink->onUserSessionOpened(session); } catch (...) {}
            }
        }
        catch (...)
        {
            static_cast<void>(mAccountModel->closeUserSession(session));
            result = UserDataOpenResult::Failed;
        }
    }

    {
        std::scoped_lock lock(mMutex);
        mBusy = false;
    }
    deliver(complete, result);
}

void AccountManager::rememberRemoteSession(const UserDataId& dataId, const adapter::RemoteRefreshToken& token) noexcept
{
    try
    {
        if (mAccountModel->saveLastSession({dataId, SavedRefreshCredential{token.value, token.gatewayOrigin}}))
        {
            return;
        }
    }
    catch (...)
    {
    }
    UCF_LOG_WARN("AccountService", "Could not remember the remote session", utilities::kAppLoggerName);
}

UserSessionCloseResult AccountManager::closeUserSession()
{
    std::optional<UserSession> session;
    std::shared_ptr<IAccountNotificationSink> sink;
    {
        std::scoped_lock lock(mMutex);
        if (mBusy || mStopping)
        {
            return UserSessionCloseResult::Busy;
        }
        if (!mSession)
        {
            return UserSessionCloseResult::NoSession;
        }
        session = mSession;
        sink = mSink.lock();
        mBusy = true;
    }

    auto result = UserSessionCloseResult::Failed;
    try
    {
        if (const auto record = mAccountModel->clearLastSession())
        {
            switch (mAccountModel->closeUserSession(*session))
            {
            case DbCloseResult::Closed:
            case DbCloseResult::AlreadyClosed:
                {
                    std::scoped_lock lock(mMutex);
                    mSession.reset();
                }
                result = UserSessionCloseResult::Closed;
                mRemoteAuthSession->signOut();
                if (sink)
                {
                    sink->onUserSessionClosed(*session);
                }
                break;
            case DbCloseResult::Busy:
                result = UserSessionCloseResult::Busy;
                [[fallthrough]];
            case DbCloseResult::Failed:
                if (!mAccountModel->saveLastSession(*record))
                {
                    UCF_LOG_WARN("AccountService", "Could not restore the startup record", utilities::kAppLoggerName);
                }
                break;
            }
        }
    }
    catch (...)
    {
        // The session stays closed once its database and in-memory state have been released.
    }

    {
        std::scoped_lock lock(mMutex);
        mBusy = false;
    }
    return result;
}

std::optional<UserSession> AccountManager::currentSession() const
{
    std::scoped_lock lock(mMutex);
    return mSession;
}

void AccountManager::stop()
{
    {
        std::scoped_lock lock(mMutex);
        mStopping = true;
        mRemoteOperation.reset();
    }
    mWorker.shutdown();
}

} // namespace ucf::service
