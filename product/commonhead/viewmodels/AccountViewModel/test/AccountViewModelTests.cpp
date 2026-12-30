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


using VMOpenResult = commonHead::viewModels::UserDataOpenResult;
using VMCloseResult = commonHead::viewModels::UserSessionCloseResult;

class TestAccountService final
    : public IAccountService
    , public ucf::utilities::NotificationHelper<IAccountServiceCallback>
{
public:
    std::string getServiceName() const override { return "TestAccountService"; }

    void signIn(std::string, std::string, ucf::service::RemoteSignInCompletion) override {}
    void registerAndSignIn(std::string, std::string, std::string, ucf::service::RemoteSignInCompletion) override {}
    void enterGuest(ucf::service::UserDataOpenCompletion complete) override { entry = std::move(complete); }
    void restoreLastSession(ucf::service::UserDataOpenCompletion complete) override { restore = std::move(complete); }

    void finish(ucf::service::UserDataOpenCompletion& callback, ucf::service::UserDataOpenResult result)
    {
        if (result == ucf::service::UserDataOpenResult::Opened)
        {
            session = UserSession{"guest-data", "session-id", "db-id"};
            fireNotification(&IAccountServiceCallback::onUserSessionOpened, *session);
        }
        std::exchange(callback, {})(result);
    }

    ucf::service::UserSessionCloseResult closeUserSession() override
    {
        if (!session)
        {
            return ucf::service::UserSessionCloseResult::NoSession;
        }
        if (closeResult == ucf::service::UserSessionCloseResult::Closed)
        {
            const auto ended = std::exchange(session, std::nullopt);
            fireNotification(&IAccountServiceCallback::onUserSessionClosed, *ended);
        }
        return closeResult;
    }

    std::optional<UserSession> currentSession() const override { return session; }

    std::optional<UserSession> session;
    ucf::service::UserDataOpenCompletion entry;
    ucf::service::UserDataOpenCompletion restore;
    ucf::service::UserSessionCloseResult closeResult = ucf::service::UserSessionCloseResult::Closed;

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

    void onUserSessionChanged() override { selections.push_back(mViewModel.currentUserDataId()); }
    std::vector<std::optional<std::string>> selections;

private:
    const IAccountViewModel& mViewModel;
};

} // namespace

TEST_CASE_METHOD(AccountViewModelFixture, "AccountViewModel returns operation results only to their callers",
                 "[AccountViewModel]")
{
    const auto view = createViewModel();
    const auto observer = std::make_shared<AccountObserver>(*view);
    view->registerCallback(observer);
    view->initViewModel();
    std::vector<VMOpenResult> restoreResults;
    std::vector<VMOpenResult> entryResults;
    view->restoreLastSession([&](VMOpenResult result) { restoreResults.push_back(result); });
    REQUIRE(account->restore);
    view->enterGuest([&](VMOpenResult result) { entryResults.push_back(result); });
    REQUIRE(account->entry);

    account->finish(account->restore, ucf::service::UserDataOpenResult::NothingToRestore);
    CHECK(restoreResults == std::vector{VMOpenResult::NothingToRestore});
    CHECK(entryResults.empty());
    CHECK_FALSE(view->currentUserDataId());
    CHECK(observer->selections.empty());

    account->finish(account->entry, ucf::service::UserDataOpenResult::Opened);
    CHECK(view->currentUserDataId() == "guest-data");
    CHECK(observer->selections == std::vector<std::optional<std::string>>{"guest-data"});
    CHECK(restoreResults == std::vector{VMOpenResult::NothingToRestore});
    CHECK(entryResults == std::vector{VMOpenResult::Opened});

    account->closeResult = ucf::service::UserSessionCloseResult::Busy;
    CHECK(view->closeUserSession() == VMCloseResult::Busy);
    CHECK(view->currentUserDataId() == "guest-data");
    account->closeResult = ucf::service::UserSessionCloseResult::Closed;
    CHECK(view->closeUserSession() == VMCloseResult::Closed);
    CHECK(observer->selections == std::vector<std::optional<std::string>>{"guest-data", std::nullopt});
}

TEST_CASE_METHOD(AccountViewModelFixture, "AccountViewModel reads active data after a late initialization",
                 "[AccountViewModel]")
{
    account->session = UserSession{"guest-data", "session-id", "db-id"};
    const auto view = createViewModel();
    view->initViewModel();
    CHECK(view->currentUserDataId() == "guest-data");
    REQUIRE(view->currentAccount());
    CHECK(view->currentAccount()->isGuest);

    account->session->remoteAccount = ucf::service::RemoteAccountIdentity{"server-id", "Remote User"};
    const auto remote = view->currentAccount();
    REQUIRE(remote);
    CHECK_FALSE(remote->isGuest);
    CHECK(remote->userId == "server-id");
    CHECK(remote->displayName == "Remote User");
}

TEST_CASE("AccountViewModel handles a missing account service", "[AccountViewModel]")
{
    const auto view = IViewModelFactory::createInstance({})->createAccountViewModelInstance();
    REQUIRE(view);
    const auto observer = std::make_shared<AccountObserver>(*view);
    view->registerCallback(observer);
    std::optional<VMOpenResult> result;
    view->restoreLastSession([&](VMOpenResult value) { result = value; });
    CHECK(result == VMOpenResult::Failed);
    CHECK_FALSE(view->currentUserDataId());
    CHECK(view->closeUserSession() == VMCloseResult::Failed);
}
