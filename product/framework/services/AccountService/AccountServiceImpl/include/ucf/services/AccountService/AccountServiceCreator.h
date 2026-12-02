#pragma once

#include <memory>

#include <ucf/services/AccountService/AccountServiceImplExport.h>

namespace ucf::framework {

class ICoreFramework;
using ICoreFrameworkWPtr = std::weak_ptr<ICoreFramework>;

} // namespace ucf::framework

namespace ucf::service {

class IAccountService;

namespace impl {

ACCOUNT_SERVICE_IMPL_API std::shared_ptr<IAccountService> createAccountService(
    framework::ICoreFrameworkWPtr coreFramework);

} // namespace impl
} // namespace ucf::service
