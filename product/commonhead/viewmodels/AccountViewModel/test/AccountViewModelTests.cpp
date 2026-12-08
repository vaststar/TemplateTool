#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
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
constexpr auto kLoginRequestId = "login-request-1";

class TestAccountService final
    : public IAccountService
    , public ucf::utilities::NotificationHelper<IAccountServiceCallback>
{
public:
    std::string getServiceName() const override { return "TestAccountService"; }
    std::vector<ucf::service::AccountInfo> listAccounts() const override { return accountInfos; }
    std::optional<ucf::service::AccountInfo> getAccount(const std::string& userId) const override
    {
        const auto account = std::ranges::find(accountInfos, userId, &ucf::service::AccountInfo::userId);
        if (account == accountInfos.end())
        {
            return std::nullopt;
        }
        return *account;
    }

    std::optional<std::string> createProfile(const std::optional<std::string>& displayName) override
    {
        lastDisplayName = displayName;
        return kProfileId;
    }

    void updateCurrentDisplayName(const std::optional<std::string>& displayName, const std::string& requestId) override
    {
        lastDisplayName = displayName;
        fireNotification(&IAccountServiceCallback::onDisplayNameUpdateFinished, requestId, mSession.has_value());
    }

    void tryAutoLogin() override
    {
        for (const auto event : autoLoginEvents)
        {
            fireNotification(&IAccountServiceCallback::onAutoLoginEvent, event);
        }
    }

    void login(const std::string& userId, bool remember, const std::string& requestId) override
    {
        lastRemember = remember;
        mPendingLogin = PendingLogin{userId, requestId};
    }

    void finishLogin()
    {
        const auto login = std::exchange(mPendingLogin, std::nullopt);
        REQUIRE(login);
        if (loginResult != LoginResult::Failed)
        {
            mSession = UserSession{login->userId, "session-id", "database-id"};
            fireNotification(&IAccountServiceCallback::onUserSessionReady, *mSession);
        }
        fireNotification(&IAccountServiceCallback::onLoginFinished, login->requestId, loginResult);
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

    std::vector<ucf::service::AccountInfo> accountInfos;
    std::optional<std::string> lastDisplayName;
    std::vector<AutoLoginEvent> autoLoginEvents{AutoLoginEvent::NoRememberedAccount};
    LoginResult loginResult = LoginResult::SignedIn;
    LogoutResult logoutResult = LogoutResult::SignedOut;
    bool lastRemember = false;
    mutable int sessionReads = 0;

private:
    void initService() override {}
    void deinitService() override {}

    struct PendingLogin
    {
        std::string userId;
        std::string requestId;
    };
    std::optional<PendingLogin> mPendingLogin;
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
    void onLoginFinished(const std::string& requestId, AccountLoginResult result) override
    {
        loginResults.emplace_back(requestId, result);
    }

    void onDisplayNameUpdateFinished(const std::string& requestId, bool updated) override
    {
        displayNameResults.emplace_back(requestId, updated);
    }

    std::vector<std::optional<std::string>> accounts;
    std::vector<std::pair<std::string, bool>> displayNameResults;
    std::vector<AccountAutoLoginEvent> autoLoginEvents;
    std::vector<std::pair<std::string, AccountLoginResult>> loginResults;

private:
    const IAccountViewModel& mViewModel;
};

} // namespace

TEST_CASE_METHOD(AccountViewModelFixture, "AccountViewModel reads the current account after late creation",
                 "[AccountViewModel]")
{
    account->login(kProfileId, false, kLoginRequestId);
    account->finishLogin();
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
    const std::optional<std::string> displayName{"Example profile"};
    const auto profileId = viewModel->createProfile(displayName);
    REQUIRE(profileId == kProfileId);
    CHECK(account->lastDisplayName == displayName);
    CHECK(observer->accounts.empty());

    viewModel->login(*profileId, true, kLoginRequestId);
    CHECK(account->lastRemember);
    CHECK(observer->accounts.empty());
    CHECK(observer->loginResults.empty());
    CHECK_FALSE(viewModel->currentAccount());

    account->finishLogin();
    REQUIRE(observer->loginResults.size() == 1);
    CHECK(observer->loginResults.front().first == kLoginRequestId);
    CHECK(observer->loginResults.front().second == AccountLoginResult::SignedIn);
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
    account->loginResult = LoginResult::SignedInRememberFailed;
    const auto viewModel = createViewModel();
    const auto observer = std::make_shared<AccountObserver>(*viewModel);
    viewModel->registerCallback(observer);
    viewModel->initViewModel();

    viewModel->login(kProfileId, true, kLoginRequestId);
    account->finishLogin();
    REQUIRE(observer->loginResults.size() == 1);
    CHECK(observer->loginResults.front().first == kLoginRequestId);
    CHECK(observer->loginResults.front().second == AccountLoginResult::SignedInRememberFailed);
    CHECK(viewModel->currentAccount() == kProfileId);
    REQUIRE(observer->accounts.size() == 1);
    CHECK(observer->accounts.front() == kProfileId);
}

TEST_CASE_METHOD(AccountViewModelFixture, "AccountViewModel reports failed login without changing the current account",
                 "[AccountViewModel]")
{
    account->loginResult = LoginResult::Failed;
    const auto viewModel = createViewModel();
    const auto observer = std::make_shared<AccountObserver>(*viewModel);
    viewModel->registerCallback(observer);
    viewModel->initViewModel();

    viewModel->login(kProfileId, false, kLoginRequestId);
    account->finishLogin();
    REQUIRE(observer->loginResults.size() == 1);
    CHECK(observer->loginResults.front().first == kLoginRequestId);
    CHECK(observer->loginResults.front().second == AccountLoginResult::Failed);
    CHECK(observer->accounts.empty());
    CHECK_FALSE(viewModel->currentAccount());
}

TEST_CASE_METHOD(AccountViewModelFixture, "AccountViewModel keeps the current account when logout fails",
                 "[AccountViewModel]")
{
    const auto failure = GENERATE(
        std::pair{LogoutResult::Busy, AccountLogoutResult::Busy},
        std::pair{LogoutResult::RememberUpdateFailed, AccountLogoutResult::RememberUpdateFailed},
        std::pair{LogoutResult::StorageReleaseFailed, AccountLogoutResult::StorageReleaseFailed});
    account->login(kProfileId, false, kLoginRequestId);
    account->finishLogin();
    account->logoutResult = failure.first;
    const auto viewModel = createViewModel();
    const auto observer = std::make_shared<AccountObserver>(*viewModel);
    viewModel->registerCallback(observer);
    viewModel->initViewModel();

    CHECK(viewModel->logout() == failure.second);
    CHECK(viewModel->currentAccount() == kProfileId);
    CHECK(observer->accounts.empty());
}

TEST_CASE_METHOD(AccountViewModelFixture, "AccountViewModel forwards account lists and details",
                 "[AccountViewModel]")
{
    const auto viewModel = createViewModel();
    CHECK(viewModel->listAccounts().empty());
    CHECK_FALSE(viewModel->getAccount(kProfileId));

    account->accountInfos = {{kProfileId, "Example Profile", "example", "example@example.test"}};
    const std::vector<commonHead::viewModels::AccountInfo> expected{
        {kProfileId, "Example Profile", "example", "example@example.test"}};
    CHECK(viewModel->listAccounts() == expected);
    CHECK(viewModel->getAccount(kProfileId) == expected.front());
    CHECK_FALSE(viewModel->getAccount("unknown"));

    account->accountInfos.clear();
    CHECK(viewModel->listAccounts().empty());
}

TEST_CASE_METHOD(AccountViewModelFixture, "AccountViewModel forwards display name updates and their request IDs",
                 "[AccountViewModel]")
{
    const auto viewModel = createViewModel();
    const auto observer = std::make_shared<AccountObserver>(*viewModel);
    viewModel->registerCallback(observer);
    viewModel->initViewModel();

    viewModel->updateCurrentDisplayName(std::nullopt, "rejected");
    CHECK_FALSE(account->lastDisplayName);

    account->login(kProfileId, false, kLoginRequestId);
    account->finishLogin();
    const std::optional<std::string> displayName{"Updated profile"};
    viewModel->updateCurrentDisplayName(displayName, "accepted");
    CHECK(account->lastDisplayName == displayName);
    const std::vector<std::pair<std::string, bool>> expected{{"rejected", false}, {"accepted", true}};
    CHECK(observer->displayNameResults == expected);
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
    CHECK(viewModel->listAccounts().empty());
    CHECK_FALSE(viewModel->getAccount(kProfileId));
    CHECK_FALSE(viewModel->createProfile());
    viewModel->login(kProfileId, false, kLoginRequestId);
    REQUIRE(observer->loginResults.size() == 1);
    CHECK(observer->loginResults.front().first == kLoginRequestId);
    CHECK(observer->loginResults.front().second == AccountLoginResult::ServiceUnavailable);
    CHECK(viewModel->logout() == AccountLogoutResult::ServiceUnavailable);
    CHECK_FALSE(viewModel->currentAccount());
}
