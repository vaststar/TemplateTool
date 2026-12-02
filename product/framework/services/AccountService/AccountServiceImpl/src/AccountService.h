#pragma once

#include <memory>
#include <optional>
#include <string>

#include <ucf/services/AccountService/AccountServiceCreator.h>
#include <ucf/services/AccountService/IAccountService.h>
#include <ucf/services/ClientInfoService/IClientInfoServiceCallback.h>
#include <ucf/utilities/NotificationHelper/NotificationHelper.h>

namespace ucf::service {

class AccountService final : public IAccountService,
                             public utilities::NotificationHelper<IAccountServiceCallback>,
                             public IClientInfoServiceCallback,
                             public std::enable_shared_from_this<AccountService>
{
public:
    explicit AccountService(framework::ICoreFrameworkWPtr coreFramework);
    ~AccountService() override;

    std::string getServiceName() const override;
    std::vector<ServiceDependency> dependencies() const override;
    [[nodiscard]] std::optional<std::string> createLocalProfile() override;
    [[nodiscard]] LocalLoginResult loginLocalProfile(const std::string& userId, bool remember) override;
    [[nodiscard]] LogoutResult logout() override;
    [[nodiscard]] std::optional<UserSession> currentSession() const override;

private:
    void initService() override;
    void deinitService() override;
    void onSharedDatabaseReady(const std::string& sharedDbId) override;
    void onClientInfoReady() override {}
    void onClientThemeChanged(model::ThemeType) override {}

    class DataPrivate;
    std::unique_ptr<DataPrivate> mDataPrivate;
};

} // namespace ucf::service
