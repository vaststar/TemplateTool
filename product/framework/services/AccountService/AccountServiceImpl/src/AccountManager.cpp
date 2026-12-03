#include "AccountManager.h"

#include <exception>
#include <utility>

#include <ucf/utilities/ThreadPoolUtils/ThreadPoolWrapper.h>

#include "AccountAutoLoginNotificationSink.h"
#include "AccountModel.h"

namespace ucf::service {

AccountManager::SessionTransition::SessionTransition(SessionTransition&& other) noexcept
    : mModel(std::exchange(other.mModel, nullptr))
{
}

AccountManager::SessionTransition::~SessionTransition()
{
    release();
}

void AccountManager::SessionTransition::release()
{
    if (auto* model = std::exchange(mModel, nullptr))
    {
        model->endSessionTransition();
    }
}

AccountManager::AccountManager(framework::ICoreFrameworkWPtr coreFramework)
    : mAccountModel(std::make_unique<AccountModel>(std::move(coreFramework)))
    , mAutoLoginWorker(std::make_unique<utilities::ThreadPoolWrapper>(1, "AccountAutoLogin"))
{
}

AccountManager::~AccountManager() = default;

void AccountManager::bindSharedDatabase(const std::string& dbId)
{
    static_cast<void>(mAccountModel->bindSharedDatabase(dbId));
}

void AccountManager::setAutoLoginNotificationSink(std::weak_ptr<IAccountAutoLoginNotificationSink> sink)
{
    std::scoped_lock lock(mAutoLoginMutex);
    mAutoLoginNotificationSink = std::move(sink);
}

void AccountManager::tryAutoLogin()
{
    std::shared_ptr<IAccountAutoLoginNotificationSink> sink;
    auto rejection = AutoLoginEvent::Failed;
    {
        std::scoped_lock lock(mAutoLoginMutex);
        if (mAutoLoginInFlight)
        {
            return;
        }
        mAutoLoginInFlight = true;
        sink = mAutoLoginNotificationSink.lock();
        if (mAcceptingAutoLogin)
        {
            try
            {
                auto transition = tryBeginSessionTransition();
                if (!transition)
                {
                    rejection = AutoLoginEvent::Busy;
                }
                else if (mAutoLoginWorker->submit(
                    [self = shared_from_this(), sink,
                     transition = std::make_shared<SessionTransition>(std::move(transition))] {
                        self->runAutoLogin(*transition, sink);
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

void AccountManager::stopAutoLoginWorker()
{
    {
        std::scoped_lock lock(mAutoLoginMutex);
        mAcceptingAutoLogin = false;
    }
    mAutoLoginWorker->shutdown();
}

void AccountManager::runAutoLogin(
    SessionTransition& transition, const std::shared_ptr<IAccountAutoLoginNotificationSink>& sink)
{
    auto result = AutoLoginEvent::Failed;
    std::exception_ptr error;
    try
    {
        const auto candidate = readAutoLoginCandidate();
        if (!candidate.userId)
        {
            result = candidate.result;
        }
        else
        {
            if (sink)
            {
                sink->onAutoLoginEvent(AutoLoginEvent::Started);
            }
            if (const auto session = completeAutoLogin(*candidate.userId))
            {
                result = AutoLoginEvent::SignedIn;
                if (sink)
                {
                    sink->onAutoLoginSessionReady(*session);
                }
            }
        }
    }
    catch (...)
    {
        error = std::current_exception();
    }

    transition.release();
    publishAutoLoginResult(result, sink);
    if (error)
    {
        std::rethrow_exception(error);
    }
}

void AccountManager::publishAutoLoginResult(
    AutoLoginEvent result, const std::shared_ptr<IAccountAutoLoginNotificationSink>& sink)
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
    } finish{mAutoLoginMutex, mAutoLoginInFlight};

    if (sink)
    {
        sink->onAutoLoginEvent(result);
    }
}

AccountManager::SessionTransition AccountManager::tryBeginSessionTransition()
{
    return SessionTransition{mAccountModel->tryBeginSessionTransition() ? mAccountModel.get() : nullptr};
}

std::vector<std::string> AccountManager::listLocalProfiles() const
{
    return mAccountModel->listLocalProfiles();
}

std::optional<std::string> AccountManager::createLocalProfile() const
{
    return mAccountModel->createLocalProfile();
}

AccountManager::LocalLoginAttempt AccountManager::loginLocalProfile(const std::string& userId, bool remember)
{
    bool rememberSaved = false;
    auto session = establishSession([&]() -> std::optional<UserSession> {
        if (!mAccountModel->loadLocalProfileRestorePermission(userId).has_value())
        {
            return std::nullopt;
        }

        auto openedSession = mAccountModel->prepareSession(userId);
        if (openedSession)
        {
            rememberSaved = mAccountModel->saveRememberedAccount(userId, remember);
        }
        return openedSession;
    });
    return {std::move(session), rememberSaved};
}

AccountManager::AutoLoginCandidate AccountManager::readAutoLoginCandidate() const
{
    if (mAccountModel->currentSession())
    {
        return {AutoLoginEvent::AlreadySignedIn, std::nullopt};
    }

    std::optional<std::string> userId;
    if (!mAccountModel->loadAutoLoginUserId(userId))
    {
        return {AutoLoginEvent::Failed, std::nullopt};
    }
    if (!userId)
    {
        return {AutoLoginEvent::NoRememberedAccount, std::nullopt};
    }
    return {AutoLoginEvent::Started, std::move(userId)};
}

std::optional<UserSession> AccountManager::completeAutoLogin(const std::string& userId)
{
    return establishSession([&]() -> std::optional<UserSession> {
        if (!verifyAutoLogin(userId))
        {
            return std::nullopt;
        }
        return mAccountModel->prepareSession(userId);
    });
}

AccountManager::LogoutAttempt AccountManager::logout()
{
    auto session = mAccountModel->currentSession();
    if (!session)
    {
        return {LogoutResult::NoSession, std::nullopt};
    }

    if (!mAccountModel->saveRememberedAccount(session->userId, false))
    {
        return {LogoutResult::RememberUpdateFailed, std::nullopt};
    }

    const auto released = mAccountModel->releaseProfileData(session->userId);
    if (released != AccountModel::ProfileReleaseResult::Released)
    {
        const auto result = released == AccountModel::ProfileReleaseResult::Busy
            ? LogoutResult::Busy : LogoutResult::StorageReleaseFailed;
        return {result, std::nullopt};
    }

    mAccountModel->setCurrentSession(std::nullopt);
    return {LogoutResult::SignedOut, std::move(session)};
}

std::optional<UserSession> AccountManager::establishSession(
    const std::function<std::optional<UserSession>()>& authorizeAndOpen)
{
    if (mAccountModel->currentSession())
    {
        return std::nullopt;
    }

    auto session = authorizeAndOpen();
    if (session)
    {
        mAccountModel->setCurrentSession(session);
    }
    return session;
}

std::optional<UserSession> AccountManager::currentSession() const
{
    return mAccountModel->currentSession();
}

} // namespace ucf::service
