#pragma once

#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

#include <ucf/services/AccountService/IAccountService.h>

namespace ucf::service::test {

inline constexpr auto kAutoLoginTimeout = std::chrono::seconds{10};

class AutoLoginEvents final : public IAccountServiceCallback
{
public:
    explicit AutoLoginEvents(std::function<void(AutoLoginEvent)> onEvent = {})
        : mOnEvent(std::move(onEvent))
    {
    }

    void onUserSessionReady(const UserSession&) override {}

    void onAutoLoginEvent(AutoLoginEvent event) override
    {
        if (mOnEvent)
        {
            mOnEvent(event);
        }
        {
            std::scoped_lock lock(mMutex);
            mEvents.push_back(event);
            mThreadId = std::this_thread::get_id();
        }
        mChanged.notify_all();
    }

    std::vector<AutoLoginEvent> wait() const
    {
        std::unique_lock lock(mMutex);
        REQUIRE(mChanged.wait_for(lock, kAutoLoginTimeout, [&] {
            return !mEvents.empty() && mEvents.back() != AutoLoginEvent::Started;
        }));
        return mEvents;
    }

    std::vector<AutoLoginEvent> snapshot() const
    {
        std::scoped_lock lock(mMutex);
        return mEvents;
    }

    std::thread::id threadId() const
    {
        std::scoped_lock lock(mMutex);
        return mThreadId;
    }

private:
    const std::function<void(AutoLoginEvent)> mOnEvent;
    mutable std::mutex mMutex;
    mutable std::condition_variable mChanged;
    std::vector<AutoLoginEvent> mEvents;
    std::thread::id mThreadId;
};

inline void checkAutoLoginEvents(IAccountService& account, const std::vector<AutoLoginEvent>& expected)
{
    const auto events = std::make_shared<AutoLoginEvents>();
    account.registerCallback(events);
    account.tryAutoLogin();
    REQUIRE(events->wait() == expected);
    account.unRegisterCallback(events);
}

} // namespace ucf::service::test
