#pragma once

#include <ucf/services/AccountService/AccountTypes.h>

namespace ucf::service {

class IAccountServiceCallback
{
public:
    virtual ~IAccountServiceCallback() = default;
    virtual void onAccountSessionStarted(const AccountSession&) {}
    virtual void onAccountSessionEnded(const AccountSession&, AccountSessionEndReason) {}
    virtual void onAccountSessionSwitched(const AccountSession&, const AccountSession&) {}
};

} // namespace ucf::service
