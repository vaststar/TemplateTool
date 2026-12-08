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

#include "AccountNotificationSink.h"

namespace ucf::service {

class AccountService final : public IAccountService,
                             public utilities::NotificationHelper<IAccountServiceCallback>,
                             public IAccountNotificationSink,
                             public IClientInfoServiceCallback,
                             public framework::CoreFrameworkCallbackDefault,
                             public std::enable_shared_from_this<AccountService>
{
public:
    explicit AccountService(framework::ICoreFrameworkWPtr coreFramework);
    ~AccountService() override;

    std::string getServiceName() const override;
    std::vector<ServiceDependency> dependencies() const override;
    [[nodiscard]] std::vector<AccountInfo> listAccounts() const override;
    [[nodiscard]] std::optional<AccountInfo> getAccount(const std::string& userId) const override;
    [[nodiscard]] std::optional<std::string> createProfile(const std::optional<std::string>& displayName) override;
    void updateCurrentDisplayName(const std::optional<std::string>& displayName,
                                  const std::string& requestId) override;
    void tryAutoLogin() override;
    void login(const std::string& userId, bool remember, const std::string& requestId) override;
    [[nodiscard]] LogoutResult logout() override;
    [[nodiscard]] std::optional<UserSession> currentSession() const override;

private:
    void initService() override;
    void deinitService() override;
    void onCoreFrameworkExit() override;
    void onAutoLoginEvent(AutoLoginEvent event) override;
    void onDisplayNameUpdateFinished(const std::string& requestId, bool updated) override;
    void onLoginFinished(const std::string& requestId, LoginResult result) override;
    void onUserSessionReady(const UserSession& session) override;
    void onUserSessionEnded(const UserSession& session) override;
    void onSharedDatabaseReady(const std::string& sharedDbId) override;
    void onClientInfoReady() override {}
    void onClientThemeChanged(model::ThemeType) override {}

    class DataPrivate;
    std::unique_ptr<DataPrivate> mDataPrivate;
};

} // namespace ucf::service
