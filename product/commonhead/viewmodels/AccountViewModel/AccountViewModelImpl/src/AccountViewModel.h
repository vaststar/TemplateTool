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
    void restoreLastSession(UserDataOpenCompletion complete) override;
    void enterGuest(UserDataOpenCompletion complete) override;
    void signIn(std::string email, std::string password, RemoteSignInCompletion complete) override;
    void registerAndSignIn(std::string email, std::string password, std::string displayName,
                           RemoteSignInCompletion complete) override;
    UserSessionCloseResult closeUserSession() override;
    std::optional<std::string> currentUserDataId() const override;
    std::optional<ActiveAccount> currentAccount() const override;

private:
    void init() override;
    void onUserSessionOpened(const ucf::service::UserSession&) override;
    void onUserSessionClosed(const ucf::service::UserSession&) override;

    [[nodiscard]] std::shared_ptr<ucf::service::IAccountService> lockService() const;
};

} // namespace commonHead::viewModels
