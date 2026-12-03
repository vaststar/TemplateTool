#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <commonhead/CommonHeadFramework/ICommonHeadFramework.h>
#include <commonhead/viewmodels/AccountViewModel/IAccountViewModel.h>
#include <commonhead/viewmodels/ViewModelFactory/IViewModelFactory.h>
#include <ucf/CoreFramework/CoreFrameworkCreator.h>
#include <ucf/CoreFramework/ICoreFramework.h>
#include <ucf/services/AccountService/IAccountService.h>
#include <ucf/utilities/NotificationHelper/NotificationHelper.h>

namespace {

using namespace commonHead::viewModels;
using namespace ucf::service;

constexpr auto kProfileId = "local-profile-1";

class TestAccountService final
    : public IAccountService
    , public ucf::utilities::NotificationHelper<IAccountServiceCallback>
{
public:
    std::string getServiceName() const override { return "TestAccountService"; }
    std::vector<std::string> listLocalProfiles() const override { return localProfiles; }
    std::optional<std::string> createLocalProfile() override { return kProfileId; }

    void tryAutoLogin() override
    {
        for (const auto event : autoLoginEvents)
        {
            fireNotification(&IAccountServiceCallback::onAutoLoginEvent, event);
        }
    }

    LocalLoginResult loginLocalProfile(const std::string& userId, bool remember) override
    {
        lastRemember = remember;
        if (loginResult != LocalLoginResult::Failed)
        {
            mSession = UserSession{userId, "session-id", "database-id"};
            fireNotification(&IAccountServiceCallback::onUserSessionReady, *mSession);
        }
        return loginResult;
    }

    LogoutResult logout() override
    {
        if (!mSession)
        {
            return LogoutResult::NoSession;
        }
        if (logoutResult == LogoutResult::SignedOut)
        {
            const auto endedSession = std::exchange(mSession, std::nullopt);
            fireNotification(&IAccountServiceCallback::onUserSessionEnded, *endedSession);
        }
        return logoutResult;
    }

    std::optional<UserSession> currentSession() const override
    {
        ++sessionReads;
        return mSession;
    }

    std::vector<std::string> localProfiles;
    std::vector<AutoLoginEvent> autoLoginEvents{AutoLoginEvent::NoRememberedAccount};
    LocalLoginResult loginResult = LocalLoginResult::SignedIn;
    LogoutResult logoutResult = LogoutResult::SignedOut;
    bool lastRemember = false;
    mutable int sessionReads = 0;

private:
    void initService() override {}
    void deinitService() override {}

    std::optional<UserSession> mSession;
};

struct AccountViewModelFixture
{
    const std::shared_ptr<ucf::framework::ICoreFramework> core = ucf::framework::createCoreFramework();
    const std::shared_ptr<TestAccountService> account = std::make_shared<TestAccountService>();
    const std::shared_ptr<commonHead::ICommonHeadFramework> framework =
        commonHead::ICommonHeadFramework::createInstance(core);

    AccountViewModelFixture()
    {
        core->initCoreFramework();
        core->registerService<IAccountService>(account);
        core->initServices();
    }

    ~AccountViewModelFixture() { core->exitCoreFramework(); }

    std::shared_ptr<IAccountViewModel> createViewModel() const
    {
        return IViewModelFactory::createInstance(framework)->createAccountViewModelInstance();
    }
};

class AccountObserver final : public IAccountViewModelCallback
{
public:
    explicit AccountObserver(const IAccountViewModel& viewModel) : mViewModel(viewModel) {}

    void onAccountChanged() override { accounts.push_back(mViewModel.currentAccount()); }
    void onAutoLoginEvent(AccountAutoLoginEvent event) override { autoLoginEvents.push_back(event); }

    std::vector<std::optional<std::string>> accounts;
    std::vector<AccountAutoLoginEvent> autoLoginEvents;

private:
    const IAccountViewModel& mViewModel;
};

} // namespace

TEST_CASE_METHOD(AccountViewModelFixture, "AccountViewModel reads the current account after late creation",
                 "[AccountViewModel]")
{
    REQUIRE(account->loginLocalProfile(kProfileId, false) == LocalLoginResult::SignedIn);
    const auto viewModel = createViewModel();
    REQUIRE(viewModel);
    CHECK(viewModel->getViewModelName() == "AccountViewModel");
    viewModel->initViewModel();

    const auto readsBefore = account->sessionReads;
    CHECK(viewModel->currentAccount() == kProfileId);
    CHECK(viewModel->currentAccount() == kProfileId);
    CHECK(account->sessionReads == readsBefore + 2);
}

TEST_CASE_METHOD(AccountViewModelFixture, "AccountViewModel forwards account commands and notifies once per session change",
                 "[AccountViewModel]")
{
    const auto viewModel = createViewModel();
    const auto observer = std::make_shared<AccountObserver>(*viewModel);
    viewModel->registerCallback(observer);
    viewModel->initViewModel();

    CHECK_FALSE(viewModel->currentAccount());
    const auto profileId = viewModel->createLocalProfile();
    REQUIRE(profileId == kProfileId);
    CHECK(observer->accounts.empty());

    CHECK(viewModel->loginLocalProfile(*profileId, true) == AccountLoginResult::SignedIn);
    CHECK(account->lastRemember);
    REQUIRE(observer->accounts.size() == 1);
    CHECK(observer->accounts.front() == kProfileId);

    CHECK(viewModel->logout() == AccountLogoutResult::SignedOut);
    REQUIRE(observer->accounts.size() == 2);
    CHECK_FALSE(observer->accounts.back());
    CHECK_FALSE(viewModel->currentAccount());
}

TEST_CASE_METHOD(AccountViewModelFixture, "AccountViewModel keeps the signed-in account when remembering fails",
                 "[AccountViewModel]")
{
    account->loginResult = LocalLoginResult::SignedInRememberFailed;
    const auto viewModel = createViewModel();
    const auto observer = std::make_shared<AccountObserver>(*viewModel);
    viewModel->registerCallback(observer);
    viewModel->initViewModel();

    CHECK(viewModel->loginLocalProfile(kProfileId, true) == AccountLoginResult::SignedInRememberFailed);
    CHECK(viewModel->currentAccount() == kProfileId);
    REQUIRE(observer->accounts.size() == 1);
    CHECK(observer->accounts.front() == kProfileId);
}

TEST_CASE_METHOD(AccountViewModelFixture, "AccountViewModel keeps the current account when logout fails",
                 "[AccountViewModel]")
{
    const auto failure = GENERATE(
        std::pair{LogoutResult::Busy, AccountLogoutResult::Busy},
        std::pair{LogoutResult::RememberUpdateFailed, AccountLogoutResult::RememberUpdateFailed},
        std::pair{LogoutResult::StorageReleaseFailed, AccountLogoutResult::StorageReleaseFailed});
    REQUIRE(account->loginLocalProfile(kProfileId, false) == LocalLoginResult::SignedIn);
    account->logoutResult = failure.first;
    const auto viewModel = createViewModel();
    const auto observer = std::make_shared<AccountObserver>(*viewModel);
    viewModel->registerCallback(observer);
    viewModel->initViewModel();

    CHECK(viewModel->logout() == failure.second);
    CHECK(viewModel->currentAccount() == kProfileId);
    CHECK(observer->accounts.empty());
}

TEST_CASE_METHOD(AccountViewModelFixture, "AccountViewModel forwards profile list results",
                 "[AccountViewModel]")
{
    const auto viewModel = createViewModel();
    CHECK(viewModel->listLocalProfiles().empty());

    const std::vector<std::string> profiles{kProfileId};
    account->localProfiles = profiles;
    CHECK(viewModel->listLocalProfiles() == profiles);

    account->localProfiles.clear();
    CHECK(viewModel->listLocalProfiles().empty());
}

TEST_CASE_METHOD(AccountViewModelFixture, "AccountViewModel forwards auto-login events in order",
                 "[AccountViewModel]")
{
    const auto viewModel = createViewModel();
    const auto observer = std::make_shared<AccountObserver>(*viewModel);
    viewModel->registerCallback(observer);
    viewModel->initViewModel();

    account->autoLoginEvents = {AutoLoginEvent::Started, AutoLoginEvent::SignedIn};
    viewModel->tryAutoLogin();
    CHECK(observer->autoLoginEvents == std::vector{AccountAutoLoginEvent::Started, AccountAutoLoginEvent::SignedIn});

    observer->autoLoginEvents.clear();
    account->autoLoginEvents = {AutoLoginEvent::AlreadySignedIn};
    account->tryAutoLogin();
    CHECK(observer->autoLoginEvents == std::vector{AccountAutoLoginEvent::SignedIn});
}

TEST_CASE("AccountViewModel handles a missing framework", "[AccountViewModel][Api]")
{
    const auto viewModel = IViewModelFactory::createInstance({})->createAccountViewModelInstance();
    REQUIRE(viewModel);
    const auto observer = std::make_shared<AccountObserver>(*viewModel);
    viewModel->registerCallback(observer);
    viewModel->initViewModel();

    viewModel->tryAutoLogin();
    CHECK(observer->autoLoginEvents == std::vector{AccountAutoLoginEvent::Failed});
    CHECK(viewModel->listLocalProfiles().empty());
    CHECK_FALSE(viewModel->createLocalProfile());
    CHECK(viewModel->loginLocalProfile(kProfileId, false) == AccountLoginResult::ServiceUnavailable);
    CHECK(viewModel->logout() == AccountLogoutResult::ServiceUnavailable);
    CHECK_FALSE(viewModel->currentAccount());
}
