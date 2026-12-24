#include "AccountManager.h"

#include <exception>
#include <utility>

#include <ucf/utilities/ThreadPoolUtils/ThreadPoolWrapper.h>
#include <ucf/utilities/UUIDUtils/UUIDUtils.h>

#include "AccountNotificationSink.h"
#include "AccountModel.h"

namespace ucf::service {

AccountManager::SessionOperationGuard::SessionOperationGuard(SessionOperationGuard&& other) noexcept
    : mManager(std::exchange(other.mManager, nullptr))
{
}

AccountManager::SessionOperationGuard::~SessionOperationGuard()
{
    release();
}

void AccountManager::SessionOperationGuard::release()
{
    if (auto* manager = std::exchange(mManager, nullptr))
    {
        manager->endSessionOperation();
    }
}

AccountManager::AccountManager(framework::ICoreFrameworkWPtr coreFramework)
    : mAccountModel(std::make_unique<AccountModel>(std::move(coreFramework)))
    , mLoginWorker(std::make_unique<utilities::ThreadPoolWrapper>(1, "AccountLogin"))
{
}

AccountManager::~AccountManager() = default;

void AccountManager::bindSharedDatabase(const std::string& dbId)
{
    static_cast<void>(mAccountModel->bindSharedDatabase(dbId));
}

void AccountManager::setNotificationSink(std::weak_ptr<IAccountNotificationSink> sink)
{
    std::scoped_lock lock(mLoginMutex);
    mNotificationSink = std::move(sink);
}

std::shared_ptr<IAccountNotificationSink> AccountManager::notificationSink()
{
    std::scoped_lock lock(mLoginMutex);
    return mNotificationSink.lock();
}

void AccountManager::tryAutoLogin()
{
    std::shared_ptr<IAccountNotificationSink> sink;
    auto rejection = AutoLoginEvent::Failed;
    {
        std::scoped_lock lock(mLoginMutex);
        if (mAutoLoginInFlight)
        {
            return;
        }
        mAutoLoginInFlight = true;
        sink = mNotificationSink.lock();
        if (mAcceptingLogin)
        {
            try
            {
                auto guard = tryBeginSessionOperation();
                if (!guard)
                {
                    rejection = AutoLoginEvent::Busy;
                }
                else if (mLoginWorker->submit(
                    [self = shared_from_this(), sink,
                     guard = std::make_shared<SessionOperationGuard>(std::move(guard))] {
                        self->runAutoLogin(*guard, sink);
                    }))
                {
                    return;
                }
            }
            catch (...)
            {
                // A failed submission leaves the attempt with its default Failed result.
            }
        }
    }

    publishAutoLoginResult(rejection, sink);
}

void AccountManager::stopLoginWorker()
{
    {
        std::scoped_lock lock(mLoginMutex);
        mAcceptingLogin = false;
    }
    mLoginWorker->shutdown();
}

void AccountManager::runAutoLogin(
    SessionOperationGuard& guard, const std::shared_ptr<IAccountNotificationSink>& sink)
{
    auto result = AutoLoginEvent::Failed;
    auto activationResult = LoginResult::Failed;
    std::exception_ptr error;
    try
    {
        if (currentSession())
        {
            result = AutoLoginEvent::AlreadySignedIn;
        }
        else if (std::optional<std::string> userId; mAccountModel->loadAutoLoginUserId(userId))
        {
            if (!userId)
            {
                result = AutoLoginEvent::NoRememberedAccount;
            }
            else
            {
                if (sink)
                {
                    sink->onAutoLoginEvent(AutoLoginEvent::Started);
                }
                if (verifyAutoLogin(*userId))
                {
                    activateVerifiedSession(*userId, std::nullopt, sink, activationResult);
                }
            }
        }
    }
    catch (...)
    {
        error = std::current_exception();
    }

    if (activationResult == LoginResult::SignedIn)
    {
        result = AutoLoginEvent::SignedIn;
    }
    guard.release();
    publishAutoLoginResult(result, sink);
    if (error)
    {
        std::rethrow_exception(error);
    }
}

void AccountManager::publishAutoLoginResult(
    AutoLoginEvent result, const std::shared_ptr<IAccountNotificationSink>& sink)
{
    // Inline requests from terminal observers still belong to this attempt.
    struct FinishAttempt
    {
        std::mutex& mutex;
        bool& inFlight;
        ~FinishAttempt()
        {
            std::scoped_lock lock(mutex);
            inFlight = false;
        }
    } finish{mLoginMutex, mAutoLoginInFlight};

    if (sink)
    {
        sink->onAutoLoginEvent(result);
    }
}

AccountManager::SessionOperationGuard AccountManager::tryBeginSessionOperation()
{
    std::scoped_lock lock(mSessionMutex);
    if (mSessionOperationInProgress)
    {
        return SessionOperationGuard{nullptr};
    }
    mSessionOperationInProgress = true;
    return SessionOperationGuard{this};
}

void AccountManager::endSessionOperation()
{
    std::scoped_lock lock(mSessionMutex);
    mSessionOperationInProgress = false;
}

std::vector<AccountInfo> AccountManager::listAccounts() const
{
    return mAccountModel->listAccounts();
}

std::optional<AccountInfo> AccountManager::getAccount(const std::string& userId) const
{
    return mAccountModel->getAccount(userId);
}

std::optional<std::string> AccountManager::createProfile(const std::optional<std::string>& displayName) const
{
    return mAccountModel->createProfile(displayName);
}

void AccountManager::updateCurrentDisplayName(
    const std::optional<std::string>& displayName, const std::string& requestId)
{
    auto guard = tryBeginSessionOperation();
    const auto session = guard ? currentSession() : std::nullopt;
    const bool updated = session && mAccountModel->updateDisplayName(session->userId, displayName);

    guard.release();
    if (const auto sink = notificationSink())
    {
        sink->onDisplayNameUpdateFinished(requestId, updated);
    }
}

void AccountManager::login(const std::string& userId, bool remember, const std::string& requestId)
{
    std::shared_ptr<IAccountNotificationSink> sink;
    {
        std::scoped_lock lock(mLoginMutex);
        sink = mNotificationSink.lock();
        if (mAcceptingLogin)
        {
            try
            {
                auto guard = tryBeginSessionOperation();
                if (guard && mLoginWorker->submit(
                    [self = shared_from_this(), sink, userId, remember, requestId,
                     guard = std::make_shared<SessionOperationGuard>(std::move(guard))] {
                        self->runManualLogin(userId, remember, requestId, *guard, sink);
                    }))
                {
                    return;
                }
            }
            catch (...)
            {
                // Failure to submit the request is reported below.
            }
        }
    }

    if (sink)
    {
        sink->onLoginFinished(requestId, LoginResult::Failed);
    }
}

void AccountManager::runManualLogin(
    const std::string& userId, bool remember, const std::string& requestId,
    SessionOperationGuard& guard, const std::shared_ptr<IAccountNotificationSink>& sink)
{
    auto result = LoginResult::Failed;
    std::exception_ptr error;
    try
    {
        if (!currentSession() && verifyManualLogin(userId))
        {
            activateVerifiedSession(userId, remember, sink, result);
        }
    }
    catch (...)
    {
        error = std::current_exception();
    }

    guard.release();
    if (sink)
    {
        sink->onLoginFinished(requestId, result);
    }
    if (error)
    {
        std::rethrow_exception(error);
    }
}

bool AccountManager::verifyManualLogin(const std::string& userId) const
{
    // Local manual sign-in only requires a profile. The flag applies to restoration.
    return mAccountModel->loadLocalProfileRestorePermission(userId).has_value();
}

void AccountManager::activateVerifiedSession(
    const std::string& userId, std::optional<bool> remember,
    const std::shared_ptr<IAccountNotificationSink>& sink, LoginResult& result)
{
    UserSession session{userId, utilities::UUIDUtils::generateUUID(), {}};
    auto dbId = mAccountModel->prepareProfileData(userId);
    if (!dbId)
    {
        return;
    }
    session.dbId = std::move(*dbId);

    const bool rememberSaved = !remember.has_value() || mAccountModel->saveRememberedAccount(userId, *remember);
    activateSession(session);
    // Record the committed result before synchronously notifying subscribers.
    result = rememberSaved ? LoginResult::SignedIn : LoginResult::SignedInRememberFailed;
    if (sink)
    {
        sink->onUserSessionReady(session);
    }
}

LogoutResult AccountManager::logout()
{
    const auto guard = tryBeginSessionOperation();
    if (!guard)
    {
        return LogoutResult::Busy;
    }

    const auto session = currentSession();
    if (!session)
    {
        return LogoutResult::NoSession;
    }

    if (!mAccountModel->saveRememberedAccount(session->userId, false))
    {
        return LogoutResult::RememberUpdateFailed;
    }

    const auto released = mAccountModel->releaseProfileData(session->userId);
    if (released != AccountModel::ProfileReleaseResult::Released)
    {
        return released == AccountModel::ProfileReleaseResult::Busy
            ? LogoutResult::Busy : LogoutResult::StorageReleaseFailed;
    }

    removeCurrentSession(session->userId);
    if (const auto sink = notificationSink())
    {
        sink->onUserSessionEnded(*session);
    }
    return LogoutResult::SignedOut;
}

void AccountManager::activateSession(const UserSession& session)
{
    auto userId = session.userId;
    std::scoped_lock lock(mSessionMutex);
    mAccountModel->storeSession(session);
    mCurrentUserId = std::move(userId);
}

void AccountManager::removeCurrentSession(const std::string& userId)
{
    std::scoped_lock lock(mSessionMutex);
    mAccountModel->removeSession(userId);
    mCurrentUserId.reset();
}

std::optional<UserSession> AccountManager::currentSession() const
{
    std::scoped_lock lock(mSessionMutex);
    return mCurrentUserId ? mAccountModel->sessionForUser(*mCurrentUserId) : std::nullopt;
}

} // namespace ucf::service
