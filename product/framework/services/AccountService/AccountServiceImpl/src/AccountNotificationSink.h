#pragma once

#include <ucf/services/AccountService/AccountTypes.h>

namespace ucf::service {

class IAccountNotificationSink
{
public:
    virtual ~IAccountNotificationSink() = default;

    virtual void onAutoLoginEvent(AutoLoginEvent event) = 0;
    virtual void onDisplayNameUpdateFinished(const std::string& requestId, bool updated) = 0;
    virtual void onLoginFinished(const std::string& requestId, LoginResult result) = 0;
    virtual void onUserSessionReady(const UserSession& session) = 0;
    virtual void onUserSessionEnded(const UserSession& session) = 0;
};

} // namespace ucf::service
