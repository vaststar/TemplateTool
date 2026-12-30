#pragma once

#include <ucf/services/AccountService/AccountTypes.h>

namespace ucf::service {

class IAccountServiceCallback
{
public:
    virtual ~IAccountServiceCallback() = default;
    virtual void onAccountSessionChanged(const std::optional<AccountSession>&,
                                         const std::optional<AccountSession>&, AccountSessionChange) {}
};

} // namespace ucf::service
