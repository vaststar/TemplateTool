#include "AccountManager.h"

#include <utility>

#include "AccountModel.h"

namespace ucf::service {

AccountManager::SessionTransition::~SessionTransition()
{
    if (mModel)
    {
        mModel->endSessionTransition();
    }
}

AccountManager::AccountManager(framework::ICoreFrameworkWPtr coreFramework)
    : mAccountModel(std::make_unique<AccountModel>(std::move(coreFramework)))
{
}

AccountManager::~AccountManager() = default;

AccountModel& AccountManager::getAccountModel()
{
    return *mAccountModel;
}

AccountManager::SessionTransition AccountManager::tryBeginSessionTransition()
{
    return SessionTransition{mAccountModel->tryBeginSessionTransition() ? mAccountModel.get() : nullptr};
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

std::optional<UserSession> AccountManager::restoreSession()
{
    return establishSession([&]() -> std::optional<UserSession> {
        const auto userId = mAccountModel->loadAutoLoginUserId();
        if (!userId || !verifyAutoLogin(*userId))
        {
            return std::nullopt;
        }
        return mAccountModel->prepareSession(*userId);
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
