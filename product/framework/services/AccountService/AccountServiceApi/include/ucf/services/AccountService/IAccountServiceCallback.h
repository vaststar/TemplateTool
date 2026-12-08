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
    virtual void onDisplayNameUpdateFinished(const std::string& /*requestId*/, bool /*updated*/) {}
    // A successful request publishes onUserSessionReady before onLoginFinished.
    virtual void onLoginFinished(const std::string& /*requestId*/, LoginResult /*result*/) {}
};

} // namespace ucf::service
