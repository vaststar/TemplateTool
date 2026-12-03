#pragma once

#include <ucf/services/AccountService/AccountTypes.h>

namespace ucf::service {

class IAccountAutoLoginNotificationSink
{
public:
    virtual ~IAccountAutoLoginNotificationSink() = default;

    virtual void onAutoLoginEvent(AutoLoginEvent event) = 0;
    virtual void onAutoLoginSessionReady(const UserSession& session) = 0;
};

} // namespace ucf::service
