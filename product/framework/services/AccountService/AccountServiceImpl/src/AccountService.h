#pragma once

#include <memory>

#include <ucf/services/AccountService/IAccountService.h>

namespace ucf::framework { class ICoreFramework; }

namespace ucf::service {

class AccountManager;

class AccountService final : public IAccountService
{
public:
    explicit AccountService(std::weak_ptr<framework::ICoreFramework> framework);
    ~AccountService() override;

    std::string getServiceName() const override;
    std::vector<ServiceDependency> dependencies() const override;

    std::optional<std::vector<model::Account>> listAccounts() const override;
    std::optional<model::Account> createAccount(std::string displayName) override;
    bool renameAccount(const std::string& accountId, std::string displayName) override;

protected:
    void initService() override;
    void deinitService() override;

private:
    const std::unique_ptr<AccountManager> mManager;
};

} // namespace ucf::service
