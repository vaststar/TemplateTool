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
    std::vector<std::string> listLocalProfiles() const override;
    std::optional<std::string> createLocalProfile() override;
    void tryAutoLogin() override;
    AccountLoginResult loginLocalProfile(const std::string& profileId, bool remember) override;
    AccountLogoutResult logout() override;
    std::optional<std::string> currentAccount() const override;

private:
    void init() override;
    void onAutoLoginEvent(ucf::service::AutoLoginEvent event) override;
    void onUserSessionReady(const ucf::service::UserSession&) override;
    void onUserSessionEnded(const ucf::service::UserSession&) override;

    [[nodiscard]] std::shared_ptr<ucf::service::IAccountService> lockService() const;
};

} // namespace commonHead::viewModels
