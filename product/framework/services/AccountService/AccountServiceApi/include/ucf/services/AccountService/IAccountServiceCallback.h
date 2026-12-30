#pragma once

#include <ucf/services/AccountService/AccountTypes.h>

namespace ucf::service {

class IAccountServiceCallback
{
public:
    virtual ~IAccountServiceCallback() = default;
    virtual void onUserSessionOpened(const UserSession&) {}
    virtual void onUserSessionClosed(const UserSession&) {}
};

} // namespace ucf::service
