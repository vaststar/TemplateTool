#include "AccountService.h"

#include <utility>

#include <ucf/services/AccountService/AccountServiceCreator.h>
#include <ucf/services/ClientInfoService/IClientInfoService.h>
#include <ucf/services/DataWarehouseService/IDataWarehouseService.h>

#include "AccountManager.h"

namespace ucf::service {

namespace impl {
std::shared_ptr<IAccountService> createAccountService(std::weak_ptr<framework::ICoreFramework> framework)
{
    return std::make_shared<AccountService>(std::move(framework));
}
} // namespace impl

AccountService::AccountService(std::weak_ptr<framework::ICoreFramework> framework)
    : mManager(std::make_unique<AccountManager>(std::move(framework)))
{
}

AccountService::~AccountService() = default;

std::string AccountService::getServiceName() const
{
    return "AccountService";
}

std::vector<ServiceDependency> AccountService::dependencies() const
{
    return {
        {typeid(IClientInfoService), DependencyKind::Required},
        {typeid(IDataWarehouseService), DependencyKind::Required},
    };
}

std::optional<std::vector<model::Account>> AccountService::listAccounts() const
{
    return mManager->list();
}

std::optional<model::Account> AccountService::createAccount(std::string displayName)
{
    return mManager->create(std::move(displayName));
}

bool AccountService::renameAccount(const std::string& accountId, std::string displayName)
{
    return mManager->rename(accountId, std::move(displayName));
}

void AccountService::initService()
{
}

void AccountService::deinitService()
{
}

} // namespace ucf::service
