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


const AccountSession guestSession{{AccountId{GuestAccountId}, AccountKind::Guest, {}},
                                  "session-id", "data:guest"};
const AccountId registeredId = "00000000-0000-4000-8000-000000000001";

class TestAccountService final
    : public IAccountService
    , public ucf::utilities::NotificationHelper<IAccountServiceCallback>
{
public:
    std::string getServiceName() const override { return "TestAccountService"; }

    void signIn(SignInInput input, SignInCompletion complete) override
    {
        lastInput = std::move(input);
        entry = std::move(complete);
    }

    void registerAccount(Registration, AccountCompletion<Account> complete) override
    {
        registration = std::move(complete);
    }

    void signInAsGuest(SignInCompletion complete) override { entry = std::move(complete); }
    void readLastAccountId(AccountCompletion<std::optional<AccountId>> complete) override { last = std::move(complete); }

    void finishGuest()
    {
        session = guestSession;
        fireNotification(&IAccountServiceCallback::onAccountSessionChanged, std::optional<AccountSession>{}, session, ucf::service::AccountSessionChange::SignedIn);
        std::exchange(entry, {})(*session);
    }

    void signOut(ucf::service::AccountCompletion<std::monostate> complete) override
    {
        if (busy)
        {
            complete(AccountError::Busy);
            return;
        }
        const auto ended = std::exchange(session, std::nullopt);
        fireNotification(&IAccountServiceCallback::onAccountSessionChanged, ended, session, ucf::service::AccountSessionChange::SignedOut);
        complete(std::monostate{});
    }

    std::optional<AccountAccessToken> accessToken(const AccountId&, const SessionId&) const override
    {
        return std::nullopt;
    }

    std::optional<AccountSession> currentSession() const override { return session; }

    std::optional<AccountSession> session;
    std::optional<SignInInput> lastInput;
    SignInCompletion entry;
    AccountCompletion<std::optional<AccountId>> last;
    AccountCompletion<Account> registration;
    bool busy = false;

private:
    void initService() override {}
    void deinitService() override {}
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

    void onStartupSignInStarted() override { ++startupStarted; }
    void onSignInFinished(AccountSignInKind kind, const AccountSignInResult& result) override
    {
        completed.emplace_back(kind, result);
    }
    void onSignOutFinished(AccountSignOutResult result) override { signOutResults.push_back(result); }
    void onAccountSessionChanged(commonHead::viewModels::AccountSessionChange) override
    {
        const auto current = mViewModel.currentAccount();
        selections.push_back(current ? std::optional{current->accountId} : std::nullopt);
    }

    int startupStarted = 0;
    std::vector<std::optional<std::string>> selections;
    std::vector<std::pair<AccountSignInKind, AccountSignInResult>> completed;
    std::vector<AccountSignOutResult> signOutResults;

private:
    const IAccountViewModel& mViewModel;
};

} // namespace

TEST_CASE_METHOD(AccountViewModelFixture, "AccountViewModel notifies sign-in results by action",
                 "[AccountViewModel]")
{
    const auto view = createViewModel();
    const auto observer = std::make_shared<AccountObserver>(*view);
    view->registerCallback(observer);
    view->initViewModel();
    view->signInLastAccount();
    REQUIRE(account->last);
    view->signInAsGuest();
    REQUIRE(account->entry);

    std::exchange(account->last, {})(std::optional<AccountId>{});
    REQUIRE(observer->completed.size() == 1);
    CHECK(observer->completed.front().first == AccountSignInKind::Startup);
    CHECK(observer->completed.front().second.status == AccountSignInStatus::NoSavedAccount);
    CHECK(observer->startupStarted == 0);
    CHECK_FALSE(view->currentAccount());
    CHECK(observer->selections.empty());

    account->finishGuest();
    REQUIRE(observer->completed.size() == 2);
    CHECK(observer->completed.back().first == AccountSignInKind::Guest);
    CHECK(observer->completed.back().second.status == AccountSignInStatus::SignedIn);
    REQUIRE(view->currentAccount());
    CHECK(view->currentAccount()->guest);
    CHECK(observer->selections == std::vector<std::optional<std::string>>{"guest"});

    account->busy = true;
    view->signOut();
    REQUIRE(observer->signOutResults.size() == 1);
    CHECK(observer->signOutResults.back() == AccountSignOutResult::Busy);
    CHECK(view->currentAccount().has_value());
    account->busy = false;
    view->signOut();
    REQUIRE(observer->signOutResults.size() == 2);
    CHECK(observer->signOutResults.back() == AccountSignOutResult::SignedOut);
    CHECK(observer->selections == std::vector<std::optional<std::string>>{"guest", std::nullopt});
}

TEST_CASE_METHOD(AccountViewModelFixture, "AccountViewModel reads the active account after late initialization",
                 "[AccountViewModel]")
{
    account->session = guestSession;
    const auto view = createViewModel();
    view->initViewModel();
    REQUIRE(view->currentAccount());
    CHECK(view->currentAccount()->accountId == "guest");
    CHECK(view->currentAccount()->guest);
}

TEST_CASE_METHOD(AccountViewModelFixture, "AccountViewModel uses the remembered account ID for saved sign-in",
                 "[AccountViewModel]")
{
    const auto view = createViewModel();
    const auto observer = std::make_shared<AccountObserver>(*view);
    view->registerCallback(observer);
    view->initViewModel();
    view->signInLastAccount();
    REQUIRE(account->last);
    std::exchange(account->last, {})(std::optional{registeredId});
    CHECK(observer->startupStarted == 1);
    REQUIRE(account->lastInput);
    CHECK(std::get<SavedSignIn>(*account->lastInput).accountId == registeredId);
    REQUIRE(account->entry);
    std::exchange(account->entry, {})(AccountError::SignInRequired);
    REQUIRE(observer->completed.size() == 1);
    CHECK(observer->completed.front().second.error == AccountSignInError::SignInRequired);
}

TEST_CASE_METHOD(AccountViewModelFixture, "AccountViewModel signs in after registration and preserves the login error",
                 "[AccountViewModel]")
{
    const auto view = createViewModel();
    const auto observer = std::make_shared<AccountObserver>(*view);
    view->registerCallback(observer);
    view->initViewModel();
    view->registerAndSignIn("test@example.invalid", "test-password", "Test");
    CHECK_FALSE(account->entry);
    REQUIRE(account->registration);
    std::exchange(account->registration, {})(Account{registeredId, AccountKind::Registered, "Test"});
    REQUIRE(account->lastInput);
    CHECK(std::get<PasswordSignIn>(*account->lastInput).email == "test@example.invalid");
    REQUIRE(account->entry);
    std::exchange(account->entry, {})(AccountError::ServerUnavailable);
    REQUIRE(observer->completed.size() == 1);
    CHECK(observer->completed.front().first == AccountSignInKind::Registration);
    CHECK(observer->completed.front().second.status == AccountSignInStatus::AccountCreated);
    CHECK(observer->completed.front().second.error == AccountSignInError::ServerUnavailable);
}

TEST_CASE("AccountViewModel handles a missing account service", "[AccountViewModel]")
{
    const auto view = IViewModelFactory::createInstance({})->createAccountViewModelInstance();
    REQUIRE(view);
    const auto observer = std::make_shared<AccountObserver>(*view);
    view->registerCallback(observer);
    view->signInLastAccount();
    REQUIRE(observer->completed.size() == 1);
    CHECK(observer->completed.front().second.error == AccountSignInError::Failed);
    CHECK_FALSE(view->currentAccount());
    view->signOut();
    CHECK(observer->signOutResults == std::vector{AccountSignOutResult::Failed});
}
