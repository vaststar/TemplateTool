#pragma once

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <ucf/CoreFramework/CoreFrameworkCallbackDefault.h>
#include <ucf/services/AccountService/AccountServiceCreator.h>
#include <ucf/services/AccountService/IAccountService.h>
#include <ucf/services/ClientInfoService/IClientInfoServiceCallback.h>
#include <ucf/utilities/NotificationHelper/NotificationHelper.h>

#include "AccountAutoLoginNotificationSink.h"

namespace ucf::service {

class AccountService final : public IAccountService,
                             public utilities::NotificationHelper<IAccountServiceCallback>,
                             public IAccountAutoLoginNotificationSink,
                             public IClientInfoServiceCallback,
                             public framework::CoreFrameworkCallbackDefault,
                             public std::enable_shared_from_this<AccountService>
{
public:
    explicit AccountService(framework::ICoreFrameworkWPtr coreFramework);
    ~AccountService() override;

    std::string getServiceName() const override;
    std::vector<ServiceDependency> dependencies() const override;
    [[nodiscard]] std::vector<std::string> listLocalProfiles() const override;
    [[nodiscard]] std::optional<std::string> createLocalProfile() override;
    void tryAutoLogin() override;
    [[nodiscard]] LocalLoginResult loginLocalProfile(const std::string& userId, bool remember) override;
    [[nodiscard]] LogoutResult logout() override;
    [[nodiscard]] std::optional<UserSession> currentSession() const override;

private:
    void initService() override;
    void deinitService() override;
    void onCoreFrameworkExit() override;
    void onAutoLoginEvent(AutoLoginEvent event) override;
    void onAutoLoginSessionReady(const UserSession& session) override;
    void onSharedDatabaseReady(const std::string& sharedDbId) override;
    void onClientInfoReady() override {}
    void onClientThemeChanged(model::ThemeType) override {}

    class DataPrivate;
    std::unique_ptr<DataPrivate> mDataPrivate;
};

} // namespace ucf::service
