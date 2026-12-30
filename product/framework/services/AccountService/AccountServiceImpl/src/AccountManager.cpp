#include "AccountManager.h"

#include <utility>

#include <ucf/utilities/LoggerUtils/LoggerExport.h>

#include "AccountNotificationSink.h"

namespace ucf::service {
namespace {

template <typename T>
void deliver(const AccountCompletion<T>& complete, AccountResult<T> result) noexcept
{
    if (complete)
    {
        try { complete(std::move(result)); } catch (...) {}
    }
}

AccountError accountError(adapter::AccountErrorKind error)
{
    switch (error)
    {
    case adapter::AccountErrorKind::InvalidInput: return AccountError::InvalidInput;
    case adapter::AccountErrorKind::InvalidCredentials: return AccountError::InvalidCredentials;
    case adapter::AccountErrorKind::EmailTaken: return AccountError::EmailTaken;
    case adapter::AccountErrorKind::AccountDisabled: return AccountError::AccountDisabled;
    case adapter::AccountErrorKind::RateLimited: return AccountError::RateLimited;
    case adapter::AccountErrorKind::InvalidRefreshToken:
    case adapter::AccountErrorKind::Unauthorized: return AccountError::SignInRequired;
    case adapter::AccountErrorKind::CertificateError:
    case adapter::AccountErrorKind::InvalidResponse: return AccountError::VerificationFailed;
    case adapter::AccountErrorKind::EndpointUnavailable:
    case adapter::AccountErrorKind::ServiceUnavailable:
    case adapter::AccountErrorKind::NetworkError:
    case adapter::AccountErrorKind::Timeout: return AccountError::ServerUnavailable;
    default: return AccountError::Failed;
    }
}

Account registeredAccount(adapter::AccountUser user)
{
    return {std::move(user.userId), AccountKind::Registered, std::move(user.displayName)};
}

AccountCredentials accountCredentials(adapter::AccountTokens tokens)
{
    return {std::move(tokens.refreshToken.value),
            AccountAccessToken{std::move(tokens.accessToken.value), std::chrono::steady_clock::now() + tokens.expiresIn}};
}

} // namespace

AccountManager::AccountManager(framework::ICoreFrameworkWPtr coreFramework)
    : mModel(std::make_unique<AccountModel>(coreFramework))
    , mAdapter(std::move(coreFramework))
    , mWorker(1, "Account")
{
}

void AccountManager::setNotificationSink(std::weak_ptr<IAccountNotificationSink> sink)
{
    std::scoped_lock lock(mSessionMutex);
    mSink = std::move(sink);
}

bool AccountManager::post(WorkerTask task)
{
    return !mStopping && mWorker.submit([weak = weak_from_this(), task = std::move(task)] {
        if (const auto self = weak.lock(); self && !self->mStopping)
        {
            task(*self);
        }
    });
}

void AccountManager::startCommand(WorkerTask task, CommandError onError)
{
    if (!post([task = std::move(task), onError](AccountManager& self) {
        if (self.mCommandInProgress)
        {
            onError(AccountError::Busy);
            return;
        }
        self.mCommandInProgress = true;
        try
        {
            task(self);
        }
        catch (...)
        {
            self.finishCommand();
            onError(AccountError::Failed);
        }
    }))
    {
        onError(AccountError::Failed);
    }
}

void AccountManager::finishCommand() noexcept
{
    mCommandInProgress = false;
}

template <typename T>
void AccountManager::finishCommand(const AccountCompletion<T>& complete, AccountResult<T> result) noexcept
{
    finishCommand();
    deliver(complete, std::move(result));
}

void AccountManager::readLastAccountId(AccountCompletion<std::optional<AccountId>> complete)
{
    if (!post([complete](AccountManager& self) {
        try { deliver(complete, self.mModel->readLastAccountId()); }
        catch (...) { deliver<std::optional<AccountId>>(complete, AccountError::LocalDataUnavailable); }
    }))
    {
        deliver<std::optional<AccountId>>(complete, AccountError::Failed);
    }
}

void AccountManager::signInAsGuest(SignInCompletion complete)
{
    startCommand([complete](AccountManager& self) {
        if (const auto current = self.currentSession())
        {
            if (current->account.kind == AccountKind::Guest)
            {
                self.finishCommand<AccountSession>(complete, *current);
            }
            else
            {
                self.finishCommand<AccountSession>(complete, AccountError::AlreadySignedIn);
            }
            return;
        }
        self.finishCommand(complete, self.activate(self.mModel->prepareGuest()));
    }, [complete](AccountError error) { deliver<AccountSession>(complete, error); });
}

void AccountManager::signIn(SignInInput input, SignInCompletion complete)
{
    startCommand([input = std::move(input), complete](AccountManager& self) {
        if (const auto current = self.currentSession(); current && current->account.kind == AccountKind::Registered)
        {
            self.finishCommand<AccountSession>(complete, AccountError::AlreadySignedIn);
            return;
        }
        if (const auto* password = std::get_if<PasswordSignIn>(&input))
        {
            self.signInWithPassword(*password, complete);
        }
        else
        {
            self.signInWithSavedCredential(std::get<SavedSignIn>(input), complete);
        }
    }, [complete](AccountError error) { deliver<AccountSession>(complete, error); });
}

void AccountManager::signInWithPassword(const PasswordSignIn& input, const SignInCompletion& complete)
{
    if (input.email.empty() || input.password.empty())
    {
        finishCommand<AccountSession>(complete, AccountError::InvalidInput);
        return;
    }
    mAdapter.login(input.email, input.password, [weak = weak_from_this(), complete](adapter::AccountLoginResult response) {
        if (const auto self = weak.lock())
        {
            self->post([complete, response = std::move(response)](AccountManager& manager) mutable {
                if (const auto* error = std::get_if<adapter::AccountError>(&response))
                {
                    manager.finishCommand<AccountSession>(complete, accountError(error->kind));
                    return;
                }
                try
                {
                    auto login = std::get<adapter::AccountLogin>(std::move(response));
                    auto prepared = manager.mModel->preparePasswordSignIn(registeredAccount(std::move(login.user)),
                        accountCredentials(std::move(login.tokens)));
                    manager.finishCommand(complete, manager.activate(std::move(prepared)));
                }
                catch (...)
                {
                    manager.finishCommand<AccountSession>(complete, AccountError::Failed);
                }
            });
        }
    });
}

void AccountManager::signInWithSavedCredential(const SavedSignIn& input, const SignInCompletion& complete)
{
    if (input.accountId == GuestAccountId || !isAccountId(input.accountId))
    {
        finishCommand<AccountSession>(complete, AccountError::InvalidInput);
        return;
    }

    auto result = activate(mModel->prepareSavedSignIn(input.accountId));
    std::optional<ActiveSelection> selection;
    if (const auto* session = std::get_if<AccountSession>(&result))
    {
        selection = ActiveSelection{session->account.id, session->id};
    }
    finishCommand(complete, std::move(result));
    if (selection)
    {
        refreshInBackground(std::move(*selection));
    }
}

AccountResult<AccountSession> AccountManager::activate(AccountResult<AccountId> prepared)
{
    if (const auto* error = std::get_if<AccountError>(&prepared))
    {
        return *error;
    }
    const auto previous = currentSession();
    ActiveSelection selection{std::get<AccountId>(std::move(prepared)), utilities::UUIDUtils::generateUUID()};
    auto result = mModel->activateAccount(selection.accountId, selection.sessionId,
        previous ? std::optional{previous->account.id} : std::nullopt);
    if (const auto* error = std::get_if<AccountError>(&result))
    {
        if (previous && !currentSession())
        {
            publishSessionEnded(*previous, AccountSessionEndReason::DataUnavailable);
        }
        return *error;
    }

    publishActivation(previous, std::move(selection), std::get<AccountSession>(result));
    return result;
}

void AccountManager::refreshInBackground(ActiveSelection selection)
{
    try
    {
        const auto refresh = mModel->refreshToken(selection.accountId);
        if (!refresh)
        {
            return;
        }
        mAdapter.refresh(adapter::RefreshToken{*refresh},
            [weak = weak_from_this(), selection = std::move(selection)](auto result) {
                if (const auto self = weak.lock())
                {
                    self->post([selection, result = std::move(result)](AccountManager& manager) mutable {
                        manager.finishRefresh(selection, std::move(result));
                    });
                }
            });
    }
    catch (...)
    {
        UCF_LOG_WARN("AccountService", "Could not start credential renewal", utilities::kAppLoggerName);
    }
}

void AccountManager::finishRefresh(const ActiveSelection& selection,
                                   adapter::AccountResult<adapter::AccountTokens> result)
{
    auto* tokens = std::get_if<adapter::AccountTokens>(&result);
    if (mActiveSelection != selection)
    {
        // Sign out may have raced with a refresh that already rotated its token.
        if (tokens)
        {
            requestLogout(tokens->refreshToken.value);
        }
        return;
    }
    if (tokens)
    {
        mModel->renewCredentials(selection.accountId, accountCredentials(std::move(*tokens)));
        return;
    }

    const auto error = std::get<adapter::AccountError>(result).kind;
    if (error == adapter::AccountErrorKind::InvalidRefreshToken || error == adapter::AccountErrorKind::AccountDisabled)
    {
        const auto session = currentSession();
        static_cast<void>(mModel->endAccount(selection.accountId, AccountSessionEndReason::CredentialsRejected));
        if (session)
        {
            publishSessionEnded(*session, AccountSessionEndReason::CredentialsRejected);
        }
        else
        {
            // The model no longer has a session to report.
            std::scoped_lock lock(mSessionMutex);
            mActiveSelection.reset();
        }
    }
}

void AccountManager::registerAccount(Registration input, AccountCompletion<Account> complete)
{
    startCommand([input = std::move(input), complete](AccountManager& self) {
        const auto active = self.currentSession();
        const auto& [email, password] = input.credentials;
        if ((active && active->account.kind == AccountKind::Registered) || email.empty() || password.empty())
        {
            self.finishCommand<Account>(complete, active && active->account.kind == AccountKind::Registered
                ? AccountError::AlreadySignedIn : AccountError::InvalidInput);
            return;
        }
        self.mAdapter.registerAccount(email, password, input.displayName,
            [weak = self.weak_from_this(), complete](adapter::AccountResult<adapter::AccountUser> response) {
                if (const auto manager = weak.lock())
                {
                    manager->post([complete, response = std::move(response)](AccountManager& worker) mutable {
                        if (const auto* error = std::get_if<adapter::AccountError>(&response))
                        {
                            worker.finishCommand<Account>(complete, accountError(error->kind));
                            return;
                        }
                        try
                        {
                            auto account = registeredAccount(std::get<adapter::AccountUser>(std::move(response)));
                            worker.finishCommand<Account>(complete, std::move(account));
                        }
                        catch (...)
                        {
                            worker.finishCommand<Account>(complete, AccountError::Failed);
                        }
                    });
                }
            });
    }, [complete](AccountError error) { deliver<Account>(complete, error); });
}

void AccountManager::signOut(AccountCompletion<std::monostate> complete)
{
    startCommand([complete](AccountManager& self) {
        self.finishCommand(complete, self.endSession());
    }, [complete](AccountError error) { deliver<std::monostate>(complete, error); });
}

AccountResult<std::monostate> AccountManager::endSession()
{
    const auto previous = currentSession();
    if (!previous)
    {
        return AccountError::NoSession;
    }
    auto ended = mModel->endAccount(previous->account.id, AccountSessionEndReason::SignedOut);
    if (const auto* error = std::get_if<AccountError>(&ended))
    {
        return *error;
    }

    publishSessionEnded(*previous, AccountSessionEndReason::SignedOut);
    auto token = std::get<std::optional<std::string>>(std::move(ended));
    if (token)
    {
        requestLogout(std::move(*token));
    }
    return std::monostate{};
}

void AccountManager::requestLogout(std::string refreshToken) const
{
    try
    {
        mAdapter.logout(adapter::RefreshToken{std::move(refreshToken)}, [](adapter::AccountResult<bool> result) {
            if (const auto* error = std::get_if<adapter::AccountError>(&result))
            {
                UCF_LOG_WARN("AccountService", "Logout request failed, kind: " << static_cast<int>(error->kind),
                             utilities::kAppLoggerName);
            }
        });
    }
    catch (...)
    {
        UCF_LOG_WARN("AccountService", "Could not submit logout request", utilities::kAppLoggerName);
    }
}

void AccountManager::publishActivation(const std::optional<AccountSession>& previous, ActiveSelection selection,
                                       const AccountSession& current)
{
    std::shared_ptr<IAccountNotificationSink> sink;
    {
        std::scoped_lock lock(mSessionMutex);
        mActiveSelection = std::move(selection);
        sink = mSink.lock();
    }
    if (sink)
    {
        try
        {
            if (previous)
            {
                sink->onAccountSessionSwitched(*previous, current);
            }
            else
            {
                sink->onAccountSessionStarted(current);
            }
        }
        catch (...) {}
    }
}

void AccountManager::publishSessionEnded(const AccountSession& session, AccountSessionEndReason reason)
{
    std::shared_ptr<IAccountNotificationSink> sink;
    {
        std::scoped_lock lock(mSessionMutex);
        mActiveSelection.reset();
        sink = mSink.lock();
    }
    if (sink)
    {
        try { sink->onAccountSessionEnded(session, reason); } catch (...) {}
    }
}

std::optional<AccountSession> AccountManager::currentSessionLocked() const
{
    return mActiveSelection ? mModel->session(mActiveSelection->accountId, mActiveSelection->sessionId) : std::nullopt;
}

std::optional<AccountSession> AccountManager::currentSession() const
{
    std::scoped_lock lock(mSessionMutex);
    return currentSessionLocked();
}

std::optional<AccountAccessToken> AccountManager::accessToken(const AccountId& accountId, const SessionId& sessionId) const
{
    std::scoped_lock lock(mSessionMutex);
    if (!mActiveSelection || mActiveSelection->accountId != accountId || mActiveSelection->sessionId != sessionId)
    {
        return std::nullopt;
    }
    return mModel->accessToken(accountId);
}

void AccountManager::stop()
{
    mStopping = true;
    mWorker.shutdown();
}

} // namespace ucf::service
