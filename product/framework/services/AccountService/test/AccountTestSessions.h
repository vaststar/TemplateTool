#pragma once

#include <mutex>

#include <ucf/services/ClientInfoService/IClientInfoService.h>
#include <ucf/services/DataWarehouseSchema/DataWarehouseSchemas.h>
#include <ucf/services/DataWarehouseService/DatabaseConfig.h>
#include <ucf/services/DataWarehouseService/IDataWarehouseService.h>

#include <ucf/utilities/NotificationHelper/NotificationHelper.h>

#include "AccountTestUserData.h"

namespace ucf::service::test {

// Drive the dependent service through its real account observer and real databases.
class AccountTestSessions final : public IAccountService, public utilities::NotificationHelper<IAccountServiceCallback>
{
public:
    AccountTestSessions(IDataWarehouseService& warehouse, IClientInfoService& client)
        : mWarehouse(warehouse), mClient(client)
    {
    }

    void open(const AccountId& id)
    {
        REQUIRE_FALSE(currentSession());
        const auto dbId = "data:" + id;
        const auto path = mClient.getAppDataStoragePath() + "/users/" + id + "/data.db";
        model::SqliteDBConfig config(dbId, path);
        REQUIRE(mWarehouse.initializeDB(config, db::schema::userDatabaseTables()) != InitializeDBResult::Failed);
        const AccountSession session{{id, id == GuestAccountId ? AccountKind::Guest : AccountKind::Registered, {}},
                                     std::to_string(++mSessionCount), dbId};
        {
            std::scoped_lock lock(mMutex);
            mSession = session;
        }
        fireNotification(&IAccountServiceCallback::onAccountSessionChanged, std::optional<AccountSession>{},
                         std::optional{session}, AccountSessionChange::SignedIn);
    }

    std::string getServiceName() const override { return "AccountTestSessions"; }
    std::optional<AccountAccessToken> accessToken(const AccountId&, const SessionId&) const override
    {
        return std::nullopt;
    }

    std::optional<AccountSession> currentSession() const override
    {
        std::scoped_lock lock(mMutex);
        return mSession;
    }
    void readLastAccountId(AccountCompletion<std::optional<AccountId>> done) override { done(std::optional<AccountId>{}); }
    void signIn(SignInInput, SignInCompletion done) override { done(AccountError::Failed); }
    void registerAccount(Registration, AccountCompletion<Account> done) override { done(AccountError::Failed); }

    void signInAsGuest(SignInCompletion done) override
    {
        open(AccountId{GuestAccountId});
        done(*currentSession());
    }

    void signOut(AccountCompletion<std::monostate> done) override
    {
        const auto ending = currentSession();
        REQUIRE(ending);
        REQUIRE(mWarehouse.closeDB(ending->dbId) == DbCloseResult::Closed);
        {
            std::scoped_lock lock(mMutex);
            mSession.reset();
        }
        fireNotification(&IAccountServiceCallback::onAccountSessionChanged, ending, std::optional<AccountSession>{}, AccountSessionChange::SignedOut);
        done(std::monostate{});
    }

private:
    void initService() override {}
    void deinitService() override {}

    IDataWarehouseService& mWarehouse;
    IClientInfoService& mClient;
    std::optional<AccountSession> mSession;
    mutable std::mutex mMutex;
    int mSessionCount = 0;
};

} // namespace ucf::service::test
