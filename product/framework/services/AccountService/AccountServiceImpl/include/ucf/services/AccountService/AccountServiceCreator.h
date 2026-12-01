#pragma once

#include <memory>

#include <ucf/services/AccountService/AccountServiceImplExport.h>

namespace ucf::framework { class ICoreFramework; }
namespace ucf::service { class IAccountService; }

namespace ucf::service::impl {

ACCOUNT_SERVICE_IMPL_API std::shared_ptr<IAccountService> createAccountService(std::weak_ptr<framework::ICoreFramework> framework);

} // namespace ucf::service::impl
