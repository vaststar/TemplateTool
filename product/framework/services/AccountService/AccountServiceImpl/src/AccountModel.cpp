#include "AccountModel.h"

#include <utility>

#include <ucf/services/DataWarehouseService/IDataWarehouseService.h>
#include <ucf/utilities/UUIDUtils/UUIDUtils.h>

#include "AccountDBAccess.h"

namespace ucf::service {

AccountModel::AccountModel(framework::ICoreFrameworkWPtr coreFramework)
    : mAccountDBAccess(std::make_unique<AccountDBAccess>(std::move(coreFramework)))
{
}

AccountModel::~AccountModel() = default;

bool AccountModel::bindSharedDatabase(const std::string& dbId)
{
    return mAccountDBAccess->bindSharedDatabase(dbId);
}

std::vector<std::string> AccountModel::listLocalProfiles() const
{
    return mAccountDBAccess->listLocalProfiles();
}

std::optional<std::string> AccountModel::createLocalProfile() const
{
    auto userId = utilities::UUIDUtils::generateUUID();
    if (!mAccountDBAccess->insertLocalProfile(userId))
    {
        return std::nullopt;
    }
    return userId;
}

bool AccountModel::loadAutoLoginUserId(std::optional<std::string>& candidate) const
{
    return mAccountDBAccess->loadAutoLoginUserId(candidate);
}

std::optional<bool> AccountModel::loadLocalProfileRestorePermission(const std::string& userId) const
{
    return mAccountDBAccess->loadLocalProfileRestorePermission(userId);
}

bool AccountModel::saveRememberedAccount(const std::string& userId, bool remember) const
{
    return mAccountDBAccess->saveRememberedAccount(userId, remember);
}

std::optional<UserSession> AccountModel::prepareSession(const std::string& userId) const
{
    UserSession session{userId, utilities::UUIDUtils::generateUUID(), {}};
    auto dbId = mAccountDBAccess->openUserDatabase(userId);
    if (!dbId)
    {
        return std::nullopt;
    }

    session.dbId = std::move(*dbId);
    return session;
}

AccountModel::ProfileReleaseResult AccountModel::releaseProfileData(const std::string& userId) const
{
    switch (mAccountDBAccess->closeUserDatabase(userId))
    {
    case DbCloseResult::Closed:
    case DbCloseResult::AlreadyClosed:
        return ProfileReleaseResult::Released;
    case DbCloseResult::Busy:
        return ProfileReleaseResult::Busy;
    case DbCloseResult::Failed:
        return ProfileReleaseResult::Failed;
    }
    return ProfileReleaseResult::Failed;
}

bool AccountModel::tryBeginSessionTransition()
{
    std::scoped_lock lock(mSessionMutex);
    if (mSessionInProgress)
    {
        return false;
    }
    mSessionInProgress = true;
    return true;
}

void AccountModel::endSessionTransition()
{
    std::scoped_lock lock(mSessionMutex);
    mSessionInProgress = false;
}

void AccountModel::setCurrentSession(std::optional<UserSession> session)
{
    std::scoped_lock lock(mSessionMutex);
    mCurrentSession = std::move(session);
}

std::optional<UserSession> AccountModel::currentSession() const
{
    std::scoped_lock lock(mSessionMutex);
    return mCurrentSession;
}

} // namespace ucf::service
