#pragma once

#include <ucf/services/AccountService/AccountTypes.h>

namespace ucf::service {

class IAccountNotificationSink
{
public:
    virtual ~IAccountNotificationSink() = default;
    virtual void onAccountSessionStarted(const AccountSession& session) = 0;
    virtual void onAccountSessionEnded(const AccountSession& session, AccountSessionEndReason reason) = 0;
    virtual void onAccountSessionSwitched(const AccountSession& previous, const AccountSession& current) = 0;
};

} // namespace ucf::service
