#include "AccountModel.h"

#include <utility>

#include <ucf/utilities/UUIDUtils/UUIDUtils.h>

#include "AccountDBAccess.h"

namespace ucf::service {

AccountModel::AccountModel(framework::ICoreFrameworkWPtr coreFramework)
    : mAccountDBAccess(std::make_unique<AccountDBAccess>(std::move(coreFramework)))
{
}

AccountModel::~AccountModel() = default;

std::variant<RestoreTarget, UserDataOpenResult> AccountModel::lastSession() const
{
    const auto startup = mAccountDBAccess->loadStartup();
    if (!startup)
    {
        return UserDataOpenResult::Failed;
    }
    if (!startup->last.dataId)
    {
        return UserDataOpenResult::NothingToRestore;
    }
    if (startup->last.dataId == startup->guestDataId)
    {
        return RestoreTarget{*startup->last.dataId, {}, {}};
    }
    const auto account = mAccountDBAccess->findRemoteAccount(*startup->last.dataId);
    if (!account || !startup->last.credential)
    {
        return UserDataOpenResult::SignInRequired;
    }
    return RestoreTarget{*startup->last.dataId, account, startup->last.credential};
}

AccountModel::OpenResult AccountModel::openSavedSession(const RestoreTarget& target) const
{
    auto result = openUserData(target.dataId, false);
    if (auto* session = std::get_if<UserSession>(&result))
    {
        session->remoteAccount = target.remoteAccount;
    }
    return result;
}

AccountModel::OpenResult AccountModel::enterGuest() const
{
    auto startup = mAccountDBAccess->loadStartup();
    if (!startup)
    {
        return UserDataOpenResult::Failed;
    }

    if (!startup->guestDataId)
    {
        startup->guestDataId = utilities::UUIDUtils::generateUUID();
        if (!mAccountDBAccess->saveGuestDataId(*startup->guestDataId))
        {
            return UserDataOpenResult::Failed;
        }
    }
    auto opened = openUserData(*startup->guestDataId, true);
    if (const auto* session = std::get_if<UserSession>(&opened); session && !saveLastSession({session->userDataId, {}}))
    {
        static_cast<void>(closeUserSession(*session));
        return UserDataOpenResult::Failed;
    }
    return opened;
}

AccountModel::OpenResult AccountModel::prepareRemoteUserData(const RemoteAccountIdentity& identity) const
{
    if (!mAccountDBAccess->loadStartup())
    {
        return UserDataOpenResult::Failed;
    }
    const auto dataId = mAccountDBAccess->findOrCreateRemoteDataId(identity);
    return dataId ? openUserData(*dataId, true) : OpenResult{UserDataOpenResult::Failed};
}

bool AccountModel::saveLastSession(const LastSessionRecord& record) const
{
    return mAccountDBAccess->saveLastSession(record);
}

std::optional<LastSessionRecord> AccountModel::clearLastSession() const
{
    const auto startup = mAccountDBAccess->loadStartup();
    if (!startup || !saveLastSession({}))
    {
        return std::nullopt;
    }
    return startup->last;
}

AccountModel::OpenResult AccountModel::openUserData(const UserDataId& dataId, bool createIfMissing) const
{
    auto sessionId = utilities::UUIDUtils::generateUUID();
    auto dbId = mAccountDBAccess->openUserDataDatabase(dataId, createIfMissing);
    if (!dbId)
    {
        return UserDataOpenResult::Failed;
    }
    return UserSession{dataId, std::move(sessionId), std::move(*dbId)};
}

DbCloseResult AccountModel::closeUserSession(const UserSession& session) const
{
    return mAccountDBAccess->closeUserDataDatabase(session.dbId);
}

} // namespace ucf::service
