#pragma once

#include <memory>

#include <commonhead/utilities/VMNotificationHelper/VMNotificationHelper.h>
#include <commonhead/viewmodels/AccountViewModel/IAccountViewModel.h>
#include <ucf/services/AccountService/IAccountServiceCallback.h>

namespace ucf::service {
class IAccountService;
}

namespace commonHead::viewModels {

class AccountViewModel final
    : public IAccountViewModel
    , public commonHead::utilities::VMNotificationHelper<IAccountViewModelCallback>
    , public ucf::service::IAccountServiceCallback
    , public std::enable_shared_from_this<AccountViewModel>
{
public:
    explicit AccountViewModel(commonHead::ICommonHeadFrameworkWptr commonHeadFramework);

    std::string getViewModelName() const override;
    std::vector<AccountInfo> listAccounts() const override;
    std::optional<AccountInfo> getAccount(const std::string& userId) const override;
    std::optional<std::string> createProfile(const std::optional<std::string>& displayName) override;
    void updateCurrentDisplayName(const std::optional<std::string>& displayName,
                                  const std::string& requestId) override;
    void tryAutoLogin() override;
    void login(const std::string& userId, bool remember, const std::string& requestId) override;
    AccountLogoutResult logout() override;
    std::optional<std::string> currentAccount() const override;

private:
    void init() override;
    void onDisplayNameUpdateFinished(const std::string& requestId, bool updated) override;
    void onAutoLoginEvent(ucf::service::AutoLoginEvent event) override;
    void onLoginFinished(const std::string& requestId, ucf::service::LoginResult result) override;
    void onUserSessionReady(const ucf::service::UserSession&) override;
    void onUserSessionEnded(const ucf::service::UserSession&) override;

    [[nodiscard]] std::shared_ptr<ucf::service::IAccountService> lockService() const;
};

} // namespace commonHead::viewModels
