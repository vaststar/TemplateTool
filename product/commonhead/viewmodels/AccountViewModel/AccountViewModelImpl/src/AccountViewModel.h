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
    void signInLastAccount() override;
    void signInAsGuest() override;
    void signIn(std::string email, std::string password) override;
    void registerAndSignIn(std::string email, std::string password, std::string displayName) override;
    void signOut() override;
    std::optional<AccountSummary> currentAccount() const override;

private:
    void init() override;
    void onAccountSessionChanged(const std::optional<ucf::service::AccountSession>& previous,
                                 const std::optional<ucf::service::AccountSession>& current,
                                 ucf::service::AccountSessionChange change) override;

    [[nodiscard]] ucf::service::SignInCompletion signInCompletion(AccountSignInKind kind, bool created = false);
    void finishSignIn(AccountSignInKind kind, const AccountSignInResult& result);
    [[nodiscard]] std::shared_ptr<ucf::service::IAccountService> lockService() const;
};

} // namespace commonHead::viewModels
