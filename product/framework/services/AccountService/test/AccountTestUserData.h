#pragma once

#include <chrono>
#include <future>

#include <catch2/catch_test_macros.hpp>

#include <ucf/services/AccountService/IAccountService.h>

namespace ucf::service::test {

template <typename T, typename Start>
AccountResult<T> waitForAccountResult(Start start)
{
    auto promise = std::make_shared<std::promise<AccountResult<T>>>();
    auto result = promise->get_future();
    start([promise](AccountResult<T> value) { promise->set_value(std::move(value)); });
    REQUIRE(result.wait_for(std::chrono::seconds(5)) == std::future_status::ready);
    return result.get();
}

inline AccountResult<AccountSession> openGuest(IAccountService& account)
{
    return waitForAccountResult<AccountSession>([&](auto done) { account.signInAsGuest(std::move(done)); });
}

inline AccountResult<std::optional<AccountId>> readLastAccountId(IAccountService& account)
{
    return waitForAccountResult<std::optional<AccountId>>([&](auto done) { account.readLastAccountId(std::move(done)); });
}

inline AccountResult<std::monostate> signOutAndWait(IAccountService& account)
{
    return waitForAccountResult<std::monostate>([&](auto done) { account.signOut(std::move(done)); });
}

} // namespace ucf::service::test
