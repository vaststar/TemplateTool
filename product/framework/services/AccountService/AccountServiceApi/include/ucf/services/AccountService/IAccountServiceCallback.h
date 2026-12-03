#pragma once

#include <ucf/services/AccountService/AccountTypes.h>

namespace ucf::service {

class IAccountServiceCallback
{
public:
    virtual ~IAccountServiceCallback() = default;

    virtual void onUserSessionReady(const UserSession& session) = 0;
    virtual void onUserSessionEnded(const UserSession&) {}
    virtual void onAutoLoginEvent(AutoLoginEvent) {}
};

} // namespace ucf::service
