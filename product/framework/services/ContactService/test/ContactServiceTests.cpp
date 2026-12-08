#include <catch2/catch_test_macros.hpp>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <fakes/ucf/CoreFramework/FakeCoreFramework.h>
#include <fakes/ucf/services/FakeDataWarehouseService.h>
#include <fakes/ucf/services/FakeNetworkService.h>
#include <ucf/CoreFramework/CoreFrameworkCreator.h>
#include <ucf/CoreFramework/ICoreFramework.h>
#include <ucf/services/AccountService/AccountServiceCreator.h>
#include <ucf/services/AccountService/IAccountService.h>
#include <ucf/services/ClientInfoService/ClientInfoServiceCreator.h>
#include <ucf/services/ClientInfoService/IClientInfoService.h>
#include <ucf/services/ContactService/ContactServiceCreator.h>
#include <ucf/services/ContactService/IContactService.h>
#include <ucf/services/ContactService/IContactServiceCallback.h>
#include <ucf/services/DataWarehouseSchema/DataWarehouseSchemas.h>
#include <ucf/services/DataWarehouseService/DatabaseDataRecord.h>
#include <ucf/services/DataWarehouseService/DataWarehouseServiceCreator.h>
#include <ucf/services/DataWarehouseService/IDataWarehouseService.h>
#include <ucf/utilities/NotificationHelper/NotificationHelper.h>

#include "AccountTestLogin.h"
#include "AccountTestStorage.h"

namespace {

using ucf::service::test::loginAndWait;

class TestPersonContact final : public ucf::service::model::IPersonContact
{
public:
    TestPersonContact(std::string contactId,
                      std::string personName,
                      std::string firstName,
                      std::string lastName,
                      Gender gender,
                      std::string phone,
                      std::string email,
                      ContactStatus status = ContactStatus::Active)
        : mContactId(std::move(contactId))
        , mPersonName(std::move(personName))
        , mFirstName(std::move(firstName))
        , mLastName(std::move(lastName))
        , mGender(gender)
        , mPhone(std::move(phone))
        , mEmail(std::move(email))
        , mStatus(status)
    {
    }

    std::string getContactId() const override { return mContactId; }
    ContactStatus getContactStatus() const override { return mStatus; }
    std::string getPersonName() const override { return mPersonName; }
    std::string getFirstName() const override { return mFirstName; }
    std::string getLastName() const override { return mLastName; }
    Gender getGender() const override { return mGender; }
    std::string getPhone() const override { return mPhone; }
    std::string getEmail() const override { return mEmail; }

private:
    std::string mContactId;
    std::string mPersonName;
    std::string mFirstName;
    std::string mLastName;
    Gender mGender{Gender::Unspecified};
    std::string mPhone;
    std::string mEmail;
    ContactStatus mStatus{ContactStatus::Active};
};

class TestContactCallback final : public ucf::service::IContactServiceCallback
{
public:
    enum class DirectoryEvent { Ready, Invalidated };

    void onContactDirectoryReady() override
    {
        ++readyCount;
        directoryEvents.push_back(DirectoryEvent::Ready);
        if (checkReady)
        {
            checkReady();
        }
    }

    void onContactDirectoryInvalidated() override
    {
        directoryEvents.push_back(DirectoryEvent::Invalidated);
        if (checkInvalidated)
        {
            checkInvalidated();
        }
    }
    void onPersonContactsAdded(const ucf::service::model::PersonContactArray& persons) override { addedCount += persons.size(); }
    void onContactWriteFailed(const ucf::service::ContactWriteFailure& failure) override { failures.push_back(failure); }

    std::size_t readyCount{0};
    std::size_t addedCount{0};
    std::function<void()> checkReady;
    std::function<void()> checkInvalidated;
    std::vector<DirectoryEvent> directoryEvents;
    std::vector<ucf::service::ContactWriteFailure> failures;
};

class TestAccountSessions final
    : public ucf::service::IAccountService
    , public ucf::utilities::NotificationHelper<ucf::service::IAccountServiceCallback>
{
public:
    std::string getServiceName() const override { return "TestAccountSessions"; }
    std::vector<ucf::service::AccountInfo> listAccounts() const override { return {}; }
    std::optional<ucf::service::AccountInfo> getAccount(const std::string&) const override { return std::nullopt; }
    std::optional<std::string> createProfile(const std::optional<std::string>&) override { return std::nullopt; }
    void updateCurrentDisplayName(const std::optional<std::string>&, const std::string& requestId) override
    {
        fireNotification(&ucf::service::IAccountServiceCallback::onDisplayNameUpdateFinished, requestId, false);
    }
    std::optional<ucf::service::UserSession> currentSession() const override { return mSession; }

    void tryAutoLogin() override
    {
        using ucf::service::AutoLoginEvent;
        fireNotification(&ucf::service::IAccountServiceCallback::onAutoLoginEvent,
            mSession ? AutoLoginEvent::AlreadySignedIn : AutoLoginEvent::NoRememberedAccount);
    }

    void login(const std::string& userId, bool, const std::string& requestId) override
    {
        mSession = ucf::service::UserSession{userId, std::to_string(++mSessionCount), "user:" + userId};
        fireNotification(&ucf::service::IAccountServiceCallback::onUserSessionReady, *mSession);
        fireNotification(&ucf::service::IAccountServiceCallback::onLoginFinished,
            requestId, ucf::service::LoginResult::SignedIn);
    }

    ucf::service::LogoutResult logout() override
    {
        if (const auto ended = std::exchange(mSession, std::nullopt))
        {
            fireNotification(&ucf::service::IAccountServiceCallback::onUserSessionEnded, *ended);
            return ucf::service::LogoutResult::SignedOut;
        }
        return ucf::service::LogoutResult::NoSession;
    }

private:
    void initService() override {}
    void deinitService() override {}

    std::optional<ucf::service::UserSession> mSession;
    int mSessionCount = 0;
};

struct ContactRuntime
{
    const std::shared_ptr<ucf::framework::ICoreFramework> core = ucf::framework::createCoreFramework();
    const std::shared_ptr<ucf::service::IDataWarehouseService> warehouse =
        ucf::service::impl::createDataWarehouseService(core);
    const std::shared_ptr<ucf::service::IClientInfoService> clientInfo =
        ucf::service::impl::createClientInfoService(core);
    const std::shared_ptr<ucf::service::IAccountService> account =
        ucf::service::impl::createAccountService(core);
    const std::shared_ptr<ucf::service::IContactService> contacts =
        ucf::service::impl::createContactService(core);
    const std::shared_ptr<ucf::service::fakes::FakeNetworkService> network =
        std::make_shared<ucf::service::fakes::FakeNetworkService>();
    std::unique_ptr<trompeloeil::expectation> networkName;

    ContactRuntime()
    {
        using namespace ucf::service;
        networkName = NAMED_ALLOW_CALL(*network, getServiceName()).RETURN("FakeNetworkService");
        core->initCoreFramework();
        core->registerService<IDataWarehouseService>(warehouse);
        core->registerService<IClientInfoService>(clientInfo);
        core->registerService<IAccountService>(account);
        core->registerService<INetworkService>(network);
        core->registerService<IContactService>(contacts);
        core->initServices();
    }

    ~ContactRuntime() { core->exitCoreFramework(); }
};

} // namespace

TEST_CASE("ContactService can be created through its public creator", "[ContactService]")
{
    auto fakeCoreFramework = std::make_shared<ucf::framework::fakes::FakeCoreFramework>();
    REQUIRE(fakeCoreFramework != nullptr);

    auto service = ucf::service::impl::createContactService(fakeCoreFramework);
    REQUIRE(service != nullptr);
    REQUIRE(service->getServiceName() == "ContactService");
}

TEST_CASE("ContactService preserves person profile fields", "[ContactService][Person]")
{
    using namespace ucf::service;
    using ContactStatus = model::IContact::ContactStatus;
    using Gender = model::IPersonContact::Gender;

    auto fakeCoreFramework = std::make_shared<ucf::framework::fakes::FakeCoreFramework>();
    const auto account = std::make_shared<TestAccountSessions>();
    ALLOW_CALL(*fakeCoreFramework, getServiceInternal(ANY(std::type_index)))
        .WITH(_1 == std::type_index(typeid(IAccountService)))
        .RETURN(std::static_pointer_cast<IService>(account));
    ALLOW_CALL(*fakeCoreFramework, getServiceInternal(ANY(std::type_index)))
        .WITH(_1 == std::type_index(typeid(IDataWarehouseService)))
        .RETURN(IServicePtr{});
    auto service = impl::createContactService(fakeCoreFramework);
    REQUIRE(service != nullptr);
    service->initComponent();
    REQUIRE(loginAndWait(*account, "profile-a", false) == LoginResult::SignedIn);

    service->addPersonContacts({
        std::make_shared<TestPersonContact>(
            "person-1",
            "Ada Lovelace",
            "Ada",
            "Lovelace",
            Gender::Female,
            "+44 20 0000 0000",
            "ada@example.com")
    });

    auto stored = service->getPersonContact("person-1");
    REQUIRE(stored != nullptr);
    REQUIRE(stored->getPersonName() == "Ada Lovelace");
    REQUIRE(stored->getFirstName() == "Ada");
    REQUIRE(stored->getLastName() == "Lovelace");
    REQUIRE(stored->getGender() == Gender::Female);
    REQUIRE(stored->getPhone() == "+44 20 0000 0000");
    REQUIRE(stored->getEmail() == "ada@example.com");
    REQUIRE(stored->getContactStatus() == ContactStatus::Active);

    service->updatePersonContacts({
        std::make_shared<TestPersonContact>(
            "person-1",
            "Ada Byron",
            "Ada",
            "Byron",
            Gender::Other,
            "+44 20 1111 1111",
            "ada.byron@example.com",
            ContactStatus::Inactive)
    });

    stored = service->getPersonContact("person-1");
    REQUIRE(stored != nullptr);
    REQUIRE(stored->getPersonName() == "Ada Byron");
    REQUIRE(stored->getFirstName() == "Ada");
    REQUIRE(stored->getLastName() == "Byron");
    REQUIRE(stored->getGender() == Gender::Other);
    REQUIRE(stored->getPhone() == "+44 20 1111 1111");
    REQUIRE(stored->getEmail() == "ada.byron@example.com");
    REQUIRE(stored->getContactStatus() == ContactStatus::Inactive);
    service->deinitComponent();
}

TEST_CASE("ContactService keeps memory changes and reports persistence failures", "[ContactService][Persistence]")
{
    using namespace ucf::service;

    auto fakeCoreFramework = std::make_shared<ucf::framework::fakes::FakeCoreFramework>();
    const auto account = std::make_shared<TestAccountSessions>();
    auto fakeDataWarehouseService = std::make_shared<fakes::FakeDataWarehouseService>();
    ALLOW_CALL(*fakeCoreFramework, getServiceInternal(ANY(std::type_index)))
        .WITH(_1 == std::type_index(typeid(IDataWarehouseService)))
        .RETURN(std::static_pointer_cast<IService>(fakeDataWarehouseService));
    ALLOW_CALL(*fakeCoreFramework, getServiceInternal(ANY(std::type_index)))
        .WITH(_1 == std::type_index(typeid(IAccountService)))
        .RETURN(std::static_pointer_cast<IService>(account));
    ALLOW_CALL(*fakeDataWarehouseService,
               fetchFromDatabase(ANY(std::string), ANY(std::string), ANY(model::DBColumnFields),
                                 ANY(model::ListsOfWhereCondition), ANY(model::DatabaseDataRecordsCallback),
                                 ANY(int), ANY(std::source_location)))
        .WITH(_1 == "user:profile-a")
        .LR_SIDE_EFFECT(_5(model::DatabaseDataRecords{}));
    ALLOW_CALL(*fakeDataWarehouseService, atomicWrite(ANY(std::string), ANY(std::function<bool()>)))
        .WITH(_1 == "user:profile-a")
        .RETURN(false);
    auto service = impl::createContactService(fakeCoreFramework);
    auto callback = std::make_shared<TestContactCallback>();
    service->registerCallback(callback);
    service->initComponent();
    REQUIRE(loginAndWait(*account, "profile-a", false) == LoginResult::SignedIn);

    service->addPersonContacts({std::make_shared<TestPersonContact>("person-2", "Grace Hopper", "Grace", "Hopper", TestPersonContact::Gender::Female, "", "grace@example.com")});

    const auto stored = service->getPersonContact("person-2");
    REQUIRE(stored != nullptr);
    REQUIRE(stored->getPersonName() == "Grace Hopper");
    REQUIRE(callback->addedCount == 1);
    REQUIRE(callback->failures.size() == 1);
    REQUIRE(callback->failures.front().target == ucf::service::ContactWriteTarget::Person);
    REQUIRE(callback->failures.front().action == ucf::service::ContactWriteAction::Add);
    REQUIRE(callback->failures.front().targetIds == std::vector<std::string>{"person-2"});
    REQUIRE(callback->failures.front().error == ucf::service::ContactWriteError::DatabaseWriteFailed);

    service->deinitComponent();
}

TEST_CASE("ContactService keeps SQLite contacts separate across account sessions", "[ContactService][Integration]")
{
    using namespace ucf::service;
    using db::schema::UserContactTable;
    using test::ScopedStorageRoot;
    using test::TemporaryDirectory;

    const TemporaryDirectory directory;
    const ScopedStorageRoot storageRoot{directory.path};
    bool readyAtEveryNotification = true;
    const ContactRuntime runtime;
    const auto callback = std::make_shared<TestContactCallback>();
    callback->checkReady = [&] {
        readyAtEveryNotification = runtime.contacts->isContactDirectoryReady() && readyAtEveryNotification;
    };
    callback->checkInvalidated = [&] {
        CHECK(runtime.contacts->getPersonContactList().empty());
        CHECK_FALSE(runtime.contacts->isContactDirectoryReady());
    };
    runtime.contacts->registerCallback(callback);
    runtime.clientInfo->initializeAppClient();
    REQUIRE(runtime.clientInfo->isClientInfoReady());

    const std::string contactId = "person-1";
    const auto add = [&](const std::string& name) {
        runtime.contacts->addPersonContacts({std::make_shared<TestPersonContact>(
            contactId, name, name, "", TestPersonContact::Gender::Unspecified, "", "")});
    };
    const auto checkStoredName = [&](const std::string& dbId, const std::string& expected) {
        std::string storedName;
        runtime.warehouse->fetchFromDatabase(dbId, UserContactTable::TableName,
            {UserContactTable::ContactFullNameField},
            {{UserContactTable::ContactIdField, contactId, model::DBOperatorType::Equal}},
            [&](const model::DatabaseDataRecords& rows) {
                REQUIRE(rows.size() == 1);
                storedName = rows.front().getColumnData(UserContactTable::ContactFullNameField).getStringValue();
            });
        CHECK(storedName == expected);
    };

    CHECK(runtime.contacts->getPersonContactList().empty());
    add("Signed out");
    CHECK_FALSE(runtime.contacts->getPersonContact(contactId));
    CHECK(callback->addedCount == 0);
    CHECK(callback->directoryEvents.empty());

    const auto userA = runtime.account->createProfile();
    const auto userB = runtime.account->createProfile();
    REQUIRE(userA);
    REQUIRE(userB);

    REQUIRE(loginAndWait(*runtime.account, *userA, false) == LoginResult::SignedIn);
    REQUIRE(runtime.contacts->isContactDirectoryReady());
    add("A contact");
    const auto sessionA = runtime.account->currentSession();
    REQUIRE(sessionA);
    checkStoredName(sessionA->dbId, "A contact");

    REQUIRE(runtime.account->logout() == LogoutResult::SignedOut);
    CHECK_FALSE(runtime.account->currentSession());
    CHECK_FALSE(runtime.contacts->isContactDirectoryReady());
    CHECK(runtime.contacts->getPersonContactList().empty());
    add("Still signed out");
    CHECK_FALSE(runtime.contacts->getPersonContact(contactId));
    CHECK(callback->addedCount == 1);

    REQUIRE(loginAndWait(*runtime.account, *userB, false) == LoginResult::SignedIn);
    REQUIRE(runtime.contacts->isContactDirectoryReady());
    CHECK(runtime.contacts->getPersonContactList().empty());
    add("B contact");
    const auto sessionB = runtime.account->currentSession();
    REQUIRE(sessionB);
    CHECK(sessionB->dbId != sessionA->dbId);
    const auto contactB = runtime.contacts->getPersonContact(contactId);
    REQUIRE(contactB);
    CHECK(contactB->getPersonName() == "B contact");
    checkStoredName(sessionB->dbId, "B contact");
    CHECK(callback->addedCount == 2);

    REQUIRE(runtime.account->logout() == LogoutResult::SignedOut);
    CHECK(runtime.contacts->getPersonContactList().empty());
    REQUIRE(loginAndWait(*runtime.account, *userA, false) == LoginResult::SignedIn);
    REQUIRE(runtime.contacts->isContactDirectoryReady());
    const auto restoredA = runtime.account->currentSession();
    REQUIRE(restoredA);
    CHECK(restoredA->sessionId != sessionA->sessionId);
    CHECK(restoredA->dbId == sessionA->dbId);
    const auto contactA = runtime.contacts->getPersonContact(contactId);
    REQUIRE(contactA);
    CHECK(contactA->getPersonName() == "A contact");
    checkStoredName(restoredA->dbId, "A contact");
    CHECK(callback->failures.empty());
    using Event = TestContactCallback::DirectoryEvent;
    const std::vector<Event> expectedEvents{
        Event::Ready, Event::Invalidated, Event::Ready, Event::Invalidated, Event::Ready};
    CHECK(callback->directoryEvents == expectedEvents);
    CHECK(readyAtEveryNotification);
}

TEST_CASE("ContactService ignores a delayed read after the same profile signs in again", "[ContactService][Session]")
{
    using namespace ucf::service;
    using db::schema::UserContactTable;

    const auto core = std::make_shared<ucf::framework::fakes::FakeCoreFramework>();
    const auto account = std::make_shared<TestAccountSessions>();
    const auto warehouse = std::make_shared<fakes::FakeDataWarehouseService>();
    ALLOW_CALL(*core, getServiceInternal(ANY(std::type_index)))
        .WITH(_1 == std::type_index(typeid(IAccountService)))
        .RETURN(std::static_pointer_cast<IService>(account));
    ALLOW_CALL(*core, getServiceInternal(ANY(std::type_index)))
        .WITH(_1 == std::type_index(typeid(IDataWarehouseService)))
        .RETURN(std::static_pointer_cast<IService>(warehouse));

    std::vector<model::DatabaseDataRecordsCallback> pendingPersonReads;
    std::size_t readCount = 0;
    const auto fetch = [&](const std::string& table, const model::DatabaseDataRecordsCallback& complete) {
        ++readCount;
        if (table == UserContactTable::TableName)
        {
            pendingPersonReads.push_back(complete);
            return;
        }
        complete({});
    };
    ALLOW_CALL(*warehouse, fetchFromDatabase(ANY(std::string), ANY(std::string), ANY(model::DBColumnFields),
        ANY(model::ListsOfWhereCondition), ANY(model::DatabaseDataRecordsCallback), ANY(int), ANY(std::source_location)))
        .LR_SIDE_EFFECT(fetch(_2, _5));

    const auto contacts = impl::createContactService(core);
    const auto callback = std::make_shared<TestContactCallback>();
    callback->checkInvalidated = [&] {
        CHECK(contacts->getPersonContactList().empty());
        CHECK_FALSE(contacts->isContactDirectoryReady());
    };
    contacts->registerCallback(callback);
    REQUIRE(loginAndWait(*account, "profile-a", false) == LoginResult::SignedIn);
    CHECK(pendingPersonReads.empty());
    contacts->initComponent();
    REQUIRE(pendingPersonReads.size() == 1);
    REQUIRE(account->logout() == LogoutResult::SignedOut);
    REQUIRE(loginAndWait(*account, "profile-a", false) == LoginResult::SignedIn);
    REQUIRE(pendingPersonReads.size() == 2);

    const auto completePersonRead = [&](std::size_t index, const std::string& contactId) {
        model::DatabaseDataRecord row;
        row.addColumnData(UserContactTable::ContactIdField, contactId);
        row.addColumnData(UserContactTable::ContactFullNameField, contactId);
        row.addColumnData(UserContactTable::ContactStatusField, 0);
        auto complete = std::move(pendingPersonReads[index]);
        complete({row});
    };

    completePersonRead(0, "old-contact");
    CHECK_FALSE(contacts->isContactDirectoryReady());
    CHECK(contacts->getPersonContactList().empty());
    CHECK(callback->readyCount == 0);

    completePersonRead(1, "current-contact");
    REQUIRE(contacts->isContactDirectoryReady());
    CHECK_FALSE(contacts->getPersonContact("old-contact"));
    CHECK(contacts->getPersonContact("current-contact"));
    CHECK(callback->readyCount == 1);

    const auto readsBeforeWarmLogin = readCount;
    REQUIRE(account->logout() == LogoutResult::SignedOut);
    CHECK(contacts->getPersonContactList().empty());
    CHECK_FALSE(contacts->isContactDirectoryReady());
    REQUIRE(loginAndWait(*account, "profile-a", false) == LoginResult::SignedIn);
    REQUIRE(contacts->isContactDirectoryReady());
    CHECK(readCount == readsBeforeWarmLogin);
    CHECK(callback->readyCount == 2);
    CHECK(contacts->getPersonContact("current-contact"));

    ALLOW_CALL(*warehouse, atomicWrite(ANY(std::string), ANY(std::function<bool()>))).RETURN(false);
    contacts->addPersonContacts({std::make_shared<TestPersonContact>("unpersisted", "Unpersisted",
        "", "", TestPersonContact::Gender::Unspecified, "", "")});
    CHECK(contacts->getPersonContact("unpersisted"));
    REQUIRE(callback->failures.size() == 1);
    CHECK(callback->failures.front().error == ContactWriteError::DatabaseWriteFailed);

    REQUIRE(account->logout() == LogoutResult::SignedOut);
    REQUIRE(loginAndWait(*account, "profile-a", false) == LoginResult::SignedIn);
    REQUIRE(pendingPersonReads.size() == 3);
    CHECK_FALSE(contacts->isContactDirectoryReady());
    CHECK_FALSE(contacts->getPersonContact("unpersisted"));
    completePersonRead(2, "current-contact");
    REQUIRE(contacts->isContactDirectoryReady());
    CHECK(callback->readyCount == 3);
    CHECK(contacts->getPersonContact("current-contact"));
    CHECK_FALSE(contacts->getPersonContact("unpersisted"));

    const auto previousSession = account->currentSession();
    REQUIRE(previousSession);
    const auto eventCount = callback->directoryEvents.size();
    using Event = TestContactCallback::DirectoryEvent;
    REQUIRE(loginAndWait(*account, "profile-b", false) == LoginResult::SignedIn);
    REQUIRE(callback->directoryEvents.size() == eventCount + 1);
    CHECK(callback->directoryEvents.back() == Event::Invalidated);
    REQUIRE(pendingPersonReads.size() == 4);
    completePersonRead(3, "other-profile");
    const auto readsBeforeReplacement = readCount;
    REQUIRE(loginAndWait(*account, "profile-a", false) == LoginResult::SignedIn);
    REQUIRE(callback->directoryEvents.size() == eventCount + 4);
    CHECK(callback->directoryEvents[eventCount + 2] == Event::Invalidated);
    CHECK(callback->directoryEvents.back() == Event::Ready);
    CHECK(readCount == readsBeforeReplacement);

    const auto observer = std::dynamic_pointer_cast<IAccountServiceCallback>(contacts);
    REQUIRE(observer);
    observer->onUserSessionReady(*account->currentSession());
    observer->onUserSessionEnded(*previousSession);
    CHECK(callback->directoryEvents.size() == eventCount + 4);
    CHECK(contacts->getPersonContact("current-contact"));
    CHECK_FALSE(contacts->getPersonContact("other-profile"));
    contacts->deinitComponent();
}
