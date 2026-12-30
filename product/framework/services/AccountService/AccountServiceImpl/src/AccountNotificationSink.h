#pragma once

#include <ucf/services/AccountService/AccountTypes.h>

namespace ucf::service {

class IAccountNotificationSink
{
public:
    virtual ~IAccountNotificationSink() = default;
    virtual void onAccountSessionChanged(const std::optional<AccountSession>& previous,
                                         const std::optional<AccountSession>& current, AccountSessionChange change) = 0;
};

} // namespace ucf::service
