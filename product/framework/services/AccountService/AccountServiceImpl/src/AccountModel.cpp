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

std::vector<AccountInfo> AccountModel::listAccounts() const
{
    return mAccountDBAccess->listAccounts();
}

std::optional<AccountInfo> AccountModel::getAccount(const std::string& userId) const
{
    return mAccountDBAccess->getAccount(userId);
}

std::optional<std::string> AccountModel::createProfile(const std::optional<std::string>& displayName) const
{
    auto userId = utilities::UUIDUtils::generateUUID();
    if (!mAccountDBAccess->insertProfile(userId, displayName))
    {
        return std::nullopt;
    }
    return userId;
}

bool AccountModel::updateDisplayName(
    const std::string& userId, const std::optional<std::string>& displayName) const
{
    return mAccountDBAccess->updateDisplayName(userId, displayName);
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

std::optional<std::string> AccountModel::prepareProfileData(const std::string& userId) const
{
    return mAccountDBAccess->openUserDatabase(userId);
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

void AccountModel::storeSession(const UserSession& session)
{
    mSessionsByUserId.insert_or_assign(session.userId, session);
}

std::optional<UserSession> AccountModel::sessionForUser(const std::string& userId) const
{
    const auto session = mSessionsByUserId.find(userId);
    if (session == mSessionsByUserId.end())
    {
        return std::nullopt;
    }
    return session->second;
}

void AccountModel::removeSession(const std::string& userId)
{
    mSessionsByUserId.erase(userId);
}

} // namespace ucf::service
