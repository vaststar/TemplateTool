#pragma once

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <optional>

#include <catch2/catch_test_macros.hpp>

#include <ucf/services/AccountService/IAccountService.h>
#include <ucf/services/ClientInfoService/IClientInfoService.h>
#include <ucf/services/DataWarehouseSchema/DataWarehouseSchemas.h>
#include <ucf/services/DataWarehouseService/DatabaseDataValue.h>
#include <ucf/services/DataWarehouseService/IDataWarehouseService.h>

namespace ucf::service::test {

class OpenResultWaiter final
{
public:
    void finish(UserDataOpenResult result)
    {
        const std::scoped_lock lock(mMutex);
        mResult = result;
        mChanged.notify_all();
    }

    UserDataOpenResult wait()
    {
        std::unique_lock lock(mMutex);
        REQUIRE(mChanged.wait_for(lock, std::chrono::seconds(5), [&] { return mResult.has_value(); }));
        return *mResult;
    }

private:
    std::mutex mMutex;
    std::condition_variable mChanged;
    std::optional<UserDataOpenResult> mResult;
};

inline UserDataOpenResult openAndWait(IAccountService& account, bool restore = false)
{
    const auto waiter = std::make_shared<OpenResultWaiter>();
    const auto complete = [waiter](UserDataOpenResult result) { waiter->finish(result); };
    if (restore)
    {
        account.restoreLastSession(complete);
    }
    else
    {
        account.enterGuest(complete);
    }
    return waiter->wait();
}

// Some consumer tests exercise two data scopes before remote account switching is implemented.
// Seed the installation's guest selection between sessions in those tests.
inline UserDataOpenResult openSeededGuest(IAccountService& account, IDataWarehouseService& warehouse,
                                         const IClientInfoService& clientInfo, const UserDataId& id)
{
    using Table = db::schema::AccountStartupTable;
    REQUIRE_FALSE(account.currentSession());
    const auto dbId = clientInfo.getSharedDatabaseId();
    REQUIRE(dbId);
    REQUIRE(warehouse.updateInDatabase(*dbId, Table::TableName, {Table::GuestDataIdField}, {id},
        {{Table::SlotField, 1, model::DBOperatorType::Equal}}) == 1);
    return openAndWait(account);
}

} // namespace ucf::service::test
