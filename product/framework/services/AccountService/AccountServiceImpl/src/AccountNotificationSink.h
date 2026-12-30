#pragma once

#include <ucf/services/AccountService/AccountTypes.h>

namespace ucf::service {

// Internal notifications from AccountManager to AccountService.
class IAccountNotificationSink
{
public:
    virtual ~IAccountNotificationSink() = default;

    virtual void onUserSessionOpened(const UserSession& session) = 0;
    virtual void onUserSessionClosed(const UserSession& session) = 0;
};

} // namespace ucf::service
