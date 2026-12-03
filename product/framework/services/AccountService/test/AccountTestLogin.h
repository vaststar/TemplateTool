#pragma once

#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>

#include <ucf/services/AccountService/IAccountService.h>

namespace ucf::service::test {

inline std::string nextLoginRequestId()
{
    static std::atomic<unsigned> nextId{0};
    return "test-login-" + std::to_string(nextId.fetch_add(1, std::memory_order_relaxed));
}

class LoginEvents final : public IAccountServiceCallback
{
public:
    struct Completion
    {
        LoginResult result;
        std::thread::id thread;
        bool sessionReady;
    };

    LoginEvents(std::string userId, std::string requestId)
        : mUserId(std::move(userId)), mRequestId(std::move(requestId))
    {
    }

    void onUserSessionReady(const UserSession& session) override
    {
        if (session.userId == mUserId)
        {
            std::scoped_lock lock(mMutex);
            mSessionReady = true;
        }
    }

    void onLoginFinished(const std::string& requestId, LoginResult result) override
    {
        if (requestId != mRequestId)
        {
            return;
        }
        {
            std::scoped_lock lock(mMutex);
            if (mCompletion)
            {
                return;
            }
            mCompletion = Completion{result, std::this_thread::get_id(), mSessionReady};
        }
        mChanged.notify_all();
    }

    Completion wait() const
    {
        std::unique_lock lock(mMutex);
        REQUIRE(mChanged.wait_for(lock, std::chrono::seconds{10}, [&] { return mCompletion.has_value(); }));
        return *mCompletion;
    }

private:
    const std::string mUserId;
    const std::string mRequestId;
    mutable std::mutex mMutex;
    mutable std::condition_variable mChanged;
    bool mSessionReady = false;
    std::optional<Completion> mCompletion;
};

inline LoginResult loginAndWait(IAccountService& account, const std::string& userId, bool remember)
{
    const auto requestId = nextLoginRequestId();
    const auto events = std::make_shared<LoginEvents>(userId, requestId);
    account.registerCallback(events);
    account.login(userId, remember, requestId);
    const auto completion = events->wait();
    account.unRegisterCallback(events);
    return completion.result;
}

} // namespace ucf::service::test
