#include <catch2/catch_test_macros.hpp>

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include <fakes/ucf/CoreFramework/FakeCoreFramework.h>
#include <fakes/ucf/services/FakeDataWarehouseService.h>
#include <fakes/ucf/services/FakeMediaService.h>
#include <ucf/CoreFramework/CoreFrameworkCreator.h>
#include <ucf/CoreFramework/ICoreFramework.h>
#include <ucf/services/AccountService/AccountServiceCreator.h>
#include <ucf/services/AccountService/IAccountService.h>
#include <ucf/services/CameraDirectoryService/CameraDirectoryServiceCreator.h>
#include <ucf/services/CameraDirectoryService/ICameraDirectoryService.h>
#include <ucf/services/ClientInfoService/ClientInfoServiceCreator.h>
#include <ucf/services/ClientInfoService/IClientInfoService.h>
#include <ucf/services/DataWarehouseSchema/DataWarehouseSchemas.h>
#include <ucf/services/DataWarehouseService/DatabaseDataRecord.h>
#include <ucf/services/DataWarehouseService/DataWarehouseServiceCreator.h>
#include <ucf/services/DataWarehouseService/IDataWarehouseService.h>
#include <ucf/utilities/NotificationHelper/NotificationHelper.h>

#include "AccountTestStorage.h"

namespace {

using namespace ucf::service;

class TestCamera final : public model::ICameraEntry
{
public:
    TestCamera(std::string id, std::string name, media::CameraSource source)
        : mId(std::move(id)), mName(std::move(name)), mSource(std::move(source))
    {
    }

    std::string getNodeId() const override { return mId; }
    std::string getDisplayName() const override { return mName; }
    model::CameraNodeStatus getNodeStatus() const override { return model::CameraNodeStatus::Active; }
    media::CameraSource getSource() const override { return mSource; }

private:
    std::string mId;
    std::string mName;
    media::CameraSource mSource;
};

class DirectoryObserver final : public ICameraDirectoryServiceCallback
{
public:
    enum class Event { Ready, Invalidated };

    void onCameraDirectoryReady() override
    {
        events.push_back(Event::Ready);
        if (const auto service = directory.lock())
        {
            readyFromCallback = service->isCameraDirectoryReady();
        }
    }
    void onCameraDirectoryInvalidated() override { events.push_back(Event::Invalidated); }
    void onCamerasAdded(const model::CameraEntryArray& cameras) override { addedCount += cameras.size(); }

    std::weak_ptr<ICameraDirectoryService> directory;
    bool readyFromCallback = false;
    std::vector<Event> events;
    std::size_t addedCount = 0;
};

class TestAccountSessions final
    : public IAccountService
    , public ucf::utilities::NotificationHelper<IAccountServiceCallback>
{
public:
    void publishSession(std::string sessionId)
    {
        mSession = UserSession{"profile", std::move(sessionId), "user:profile"};
        fireNotification(&IAccountServiceCallback::onUserSessionReady, *mSession);
    }

    std::string getServiceName() const override { return "TestAccountSessions"; }
    std::optional<std::string> createLocalProfile() override { return std::nullopt; }
    LocalLoginResult loginLocalProfile(const std::string&, bool) override { return LocalLoginResult::Failed; }
    std::optional<UserSession> currentSession() const override { return mSession; }

    LogoutResult logout() override
    {
        if (const auto ended = std::exchange(mSession, std::nullopt))
        {
            fireNotification(&IAccountServiceCallback::onUserSessionEnded, *ended);
            return LogoutResult::SignedOut;
        }
        return LogoutResult::NoSession;
    }

private:
    void initService() override {}
    void deinitService() override {}

    std::optional<UserSession> mSession;
};

struct CameraRuntime
{
    const std::shared_ptr<ucf::framework::ICoreFramework> core = ucf::framework::createCoreFramework();
    const std::shared_ptr<IDataWarehouseService> warehouse = impl::createDataWarehouseService(core);
    const std::shared_ptr<IClientInfoService> clientInfo = impl::createClientInfoService(core);
    const std::shared_ptr<IAccountService> account = impl::createAccountService(core);
    const std::shared_ptr<ICameraDirectoryService> directory = impl::createCameraDirectoryService(core);
    const std::shared_ptr<fakes::FakeMediaService> media = std::make_shared<fakes::FakeMediaService>();
    std::unique_ptr<trompeloeil::expectation> mediaName;

    explicit CameraRuntime(bool registerAccount = true)
    {
        mediaName = NAMED_ALLOW_CALL(*media, getServiceName()).RETURN("FakeMediaService");
        core->initCoreFramework();
        core->registerService<IDataWarehouseService>(warehouse);
        core->registerService<IClientInfoService>(clientInfo);
        if (registerAccount)
        {
            core->registerService<IAccountService>(account);
        }
        core->registerService<IMediaService>(media);
        core->registerService<ICameraDirectoryService>(directory);
        core->initServices();
    }

    ~CameraRuntime() { core->exitCoreFramework(); }
};

} // namespace

TEST_CASE("CameraDirectoryService can be created through its public creator", "[CameraDirectoryService]")
{
    auto fakeCoreFramework = std::make_shared<ucf::framework::fakes::FakeCoreFramework>();
    REQUIRE(fakeCoreFramework != nullptr);

    auto service = ucf::service::impl::createCameraDirectoryService(fakeCoreFramework);
    REQUIRE(service != nullptr);
    REQUIRE(service->getServiceName() == "CameraDirectoryService");
}

TEST_CASE("CameraDirectoryService still loads the legacy directory after the shared database opens",
          "[CameraDirectoryService][Legacy]")
{
    const test::TemporaryDirectory storage;
    const test::ScopedStorageRoot storageRoot{storage.path};
    const CameraRuntime runtime(false);
    const auto observer = std::make_shared<DirectoryObserver>();
    runtime.directory->registerCallback(observer);

    runtime.directory->loadCameraDirectory();
    CHECK_FALSE(runtime.directory->isCameraDirectoryReady());
    CHECK(observer->events.empty());
    const std::string prebindId = "prebind-camera";
    runtime.directory->addCameras({std::make_shared<TestCamera>(prebindId, "Before bind", media::LocalCameraSource{1})});
    REQUIRE(runtime.directory->getCamera(prebindId));

    const model::SqliteDBConfig unrelated{"unrelated", (storage.path / "unrelated.db").string(), ""};
    REQUIRE(runtime.warehouse->initializeDB(unrelated, db::schema::userDatabaseTables()) == InitializeDBResult::Created);
    CHECK_FALSE(runtime.directory->isCameraDirectoryReady());

    runtime.clientInfo->initializeAppClient();
    CHECK(runtime.directory->isCameraDirectoryReady());
    CHECK(runtime.directory->getCamera(prebindId));
    CHECK(observer->events == std::vector{DirectoryObserver::Event::Ready});
}

TEST_CASE("CameraDirectoryService reloads isolated SQLite directories on login", "[CameraDirectoryService][Integration]")
{
    using db::schema::CameraTable;
    using Event = DirectoryObserver::Event;

    const test::TemporaryDirectory storage;
    const test::ScopedStorageRoot storageRoot{storage.path};
    const CameraRuntime runtime;
    const auto observer = std::make_shared<DirectoryObserver>();
    runtime.directory->registerCallback(observer);
    REQUIRE(runtime.clientInfo->initializeSharedDatabase());

    const auto userA = runtime.account->createLocalProfile();
    const auto userB = runtime.account->createLocalProfile();
    REQUIRE(userA);
    REQUIRE(userB);

    const std::string cameraId = "same-camera";
    const auto cameraA = std::make_shared<TestCamera>(cameraId, "Camera A", media::LocalCameraSource{3});
    const media::NetworkCameraSource sourceB{"rtsp://camera-b.invalid/live", "tcp", 2100, 3200};
    const auto cameraB = std::make_shared<TestCamera>(cameraId, "Camera B", sourceB);

    REQUIRE(runtime.account->loginLocalProfile(*userA, false) == LocalLoginResult::SignedIn);
    REQUIRE(runtime.directory->isCameraDirectoryReady());
    runtime.directory->addCameras({cameraA});
    const auto sessionA = runtime.account->currentSession();
    REQUIRE(sessionA);

    // A row written directly to SQLite must be visible only after reloading the directory.
    const std::string diskOnlyId = "sqlite-only";
    REQUIRE(runtime.warehouse->insertIntoDatabase(sessionA->dbId, CameraTable::TableName,
        {CameraTable::NodeIdField, CameraTable::DisplayNameField, CameraTable::NodeStatusField,
            CameraTable::SourceTypeField, CameraTable::LocalIndexField},
        {{diskOnlyId, "SQLite only", 0, 0, 7}}));
    CHECK_FALSE(runtime.directory->getCamera(diskOnlyId));

    REQUIRE(runtime.account->logout() == LogoutResult::SignedOut);
    CHECK_FALSE(runtime.directory->isCameraDirectoryReady());
    CHECK(runtime.directory->getCameras().empty());
    CHECK_FALSE(runtime.directory->getCamera(cameraId));
    runtime.directory->addCameras({cameraB});
    CHECK(runtime.directory->getCameras().empty());
    CHECK(observer->addedCount == 1);

    REQUIRE(runtime.account->loginLocalProfile(*userB, false) == LocalLoginResult::SignedIn);
    REQUIRE(runtime.directory->isCameraDirectoryReady());
    CHECK(runtime.directory->getCameras().empty());
    runtime.directory->addCameras({cameraB});
    const auto sessionB = runtime.account->currentSession();
    REQUIRE(sessionB);
    CHECK(sessionB->dbId != sessionA->dbId);
    CHECK(runtime.warehouse->count(sessionB->dbId, CameraTable::TableName,
        {{CameraTable::NodeIdField, cameraId, model::DBOperatorType::Equal},
            {CameraTable::NetworkUrlField, sourceB.url, model::DBOperatorType::Equal}}) == 1);
    const auto savedB = runtime.directory->getCamera(cameraId);
    REQUIRE(savedB);
    CHECK(savedB->getDisplayName() == "Camera B");
    CHECK_FALSE(runtime.directory->getCamera(diskOnlyId));

    REQUIRE(runtime.account->logout() == LogoutResult::SignedOut);
    REQUIRE(runtime.account->loginLocalProfile(*userA, false) == LocalLoginResult::SignedIn);
    REQUIRE(runtime.directory->isCameraDirectoryReady());
    const auto savedA = runtime.directory->getCamera(cameraId);
    REQUIRE(savedA);
    CHECK(savedA->getDisplayName() == "Camera A");
    const auto restoredSource = savedA->getSource();
    const auto* local = std::get_if<media::LocalCameraSource>(&restoredSource);
    REQUIRE(local);
    CHECK(local->index == 3);
    CHECK(runtime.directory->getCamera(diskOnlyId));

    const std::vector<Event> expected{Event::Ready, Event::Invalidated, Event::Ready, Event::Invalidated, Event::Ready};
    CHECK(observer->events == expected);
}

TEST_CASE("CameraDirectoryService drops reads from a previous session of the same profile", "[CameraDirectoryService][Session]")
{
    using db::schema::CameraTable;
    using Event = DirectoryObserver::Event;

    const auto core = std::make_shared<ucf::framework::fakes::FakeCoreFramework>();
    const auto account = std::make_shared<TestAccountSessions>();
    const auto warehouse = std::make_shared<fakes::FakeDataWarehouseService>();
    ALLOW_CALL(*core, getServiceInternal(ANY(std::type_index)))
        .WITH(_1 == std::type_index(typeid(IAccountService)))
        .RETURN(std::static_pointer_cast<IService>(account));
    ALLOW_CALL(*core, getServiceInternal(ANY(std::type_index)))
        .WITH(_1 == std::type_index(typeid(IDataWarehouseService)))
        .RETURN(std::static_pointer_cast<IService>(warehouse));

    std::vector<model::DatabaseDataRecordsCallback> pendingCameraReads;
    const auto fetch = [&](const std::string& table, const model::DatabaseDataRecordsCallback& complete) {
        if (table == CameraTable::TableName)
        {
            pendingCameraReads.push_back(complete);
        }
        else
        {
            complete({});
        }
    };
    ALLOW_CALL(*warehouse, fetchFromDatabase(ANY(std::string), ANY(std::string), ANY(model::DBColumnFields),
        ANY(model::ListsOfWhereCondition), ANY(model::DatabaseDataRecordsCallback), ANY(int), ANY(std::source_location)))
        .WITH(_1 == "user:profile")
        .LR_SIDE_EFFECT(fetch(_2, _5));

    const auto directory = impl::createCameraDirectoryService(core);
    const auto observer = std::make_shared<DirectoryObserver>();
    observer->directory = directory;
    directory->registerCallback(observer);
    account->publishSession("first");
    directory->initComponent();
    REQUIRE(pendingCameraReads.size() == 1);
    REQUIRE(account->logout() == LogoutResult::SignedOut);
    directory->addCameras({std::make_shared<TestCamera>("signed-out", "Signed out", media::LocalCameraSource{})});
    CHECK(directory->getCameras().empty());
    CHECK(observer->addedCount == 0);
    account->publishSession("second");
    REQUIRE(pendingCameraReads.size() == 2);

    const auto completeRead = [&](std::size_t index, const std::string& nodeId) {
        model::DatabaseDataRecord row;
        row.addColumnData(CameraTable::NodeIdField, nodeId);
        row.addColumnData(CameraTable::DisplayNameField, nodeId);
        row.addColumnData(CameraTable::NodeStatusField, 0);
        row.addColumnData(CameraTable::SourceTypeField, 0);
        row.addColumnData(CameraTable::LocalIndexField, 0);
        auto complete = std::move(pendingCameraReads[index]);
        complete({row});
    };

    completeRead(0, "old-camera");
    CHECK_FALSE(directory->isCameraDirectoryReady());
    CHECK(directory->getCameras().empty());
    CHECK(observer->events == std::vector{Event::Invalidated});

    completeRead(1, "current-camera");
    REQUIRE(directory->isCameraDirectoryReady());
    CHECK(observer->readyFromCallback);
    CHECK_FALSE(directory->getCamera("old-camera"));
    CHECK(directory->getCamera("current-camera"));
    const std::vector<Event> expected{Event::Invalidated, Event::Ready};
    CHECK(observer->events == expected);
    directory->deinitComponent();
}
