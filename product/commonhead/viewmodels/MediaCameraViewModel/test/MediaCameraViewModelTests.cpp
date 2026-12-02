#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include <commonhead/CommonHeadFramework/ICommonHeadFramework.h>
#include <commonhead/viewmodels/CameraDirectoryViewModel/CameraDirectoryViewModelCreator.h>
#include <commonhead/viewmodels/MediaCameraViewModel/MediaCameraViewModelCreator.h>
#include <fakes/ucf/services/FakeCameraDirectoryService.h>
#include <ucf/CoreFramework/CoreFrameworkCreator.h>
#include <ucf/CoreFramework/ICoreFramework.h>
#include <ucf/services/MediaService/IMediaService.h>
#include <ucf/utilities/NotificationHelper/NotificationHelper.h>

namespace {

class CapturingMediaCameraViewModelCallback final
    : public commonHead::viewModels::IMediaCameraViewModelCallback
{
public:
    void onCameraOpenFailed() override
    {
        {
            std::scoped_lock lock(mMutex);
            ++mOpenFailedCount;
        }
        mChanged.notify_all();
    }

    bool waitForOpenFailed()
    {
        std::unique_lock lock(mMutex);
        return mChanged.wait_for(lock, std::chrono::seconds(2), [this] {
            return mOpenFailedCount > 0;
        });
    }

    std::size_t openFailedCount() const
    {
        std::scoped_lock lock(mMutex);
        return mOpenFailedCount;
    }

private:
    mutable std::mutex mMutex;
    std::condition_variable mChanged;
    std::size_t mOpenFailedCount{0};
};

class ControllableMediaService final
    : public ucf::service::IMediaService
    , public ucf::utilities::NotificationHelper<ucf::service::IMediaServiceCallback>
{
public:
    std::string getServiceName() const override { return "ControllableMediaService"; }

    std::string openCamera(const ucf::service::media::CameraSource& source) override
    {
        std::unique_lock lock(mMutex);
        mEvents.emplace_back("open");
        mOpenedSources.push_back(ucf::service::media::toKey(source));
        mOpenEntered = true;
        mChanged.notify_all();
        mChanged.wait(lock, [this] { return !mBlockOpen; });
        return "camera-id";
    }

    void releaseCamera(const std::string&) override
    {
        recordEvent("release");
    }

    std::vector<std::string> getOpenedCameras() const override { return {}; }

    ucf::service::media::IVideoFramePtr readImageData(const std::string&) override
    {
        return nullptr;
    }

    std::string startVideoCapture(
        const std::string&,
        ucf::service::VideoFrameCallback) override
    {
        recordEvent("start");
        return "subscription-id";
    }

    void stopVideoCapture(const std::string&, const std::string&) override
    {
        recordEvent("stop");
    }

    void blockOpen()
    {
        std::scoped_lock lock(mMutex);
        mBlockOpen = true;
    }

    void allowOpen()
    {
        {
            std::scoped_lock lock(mMutex);
            mBlockOpen = false;
        }
        mChanged.notify_all();
    }

    bool waitForOpenEntered()
    {
        std::unique_lock lock(mMutex);
        return mChanged.wait_for(lock, std::chrono::seconds(2), [this] {
            return mOpenEntered;
        });
    }

    bool waitForEvent(const std::string& event)
    {
        std::unique_lock lock(mMutex);
        return mChanged.wait_for(lock, std::chrono::seconds(2), [this, &event] {
            return std::find(mEvents.begin(), mEvents.end(), event) != mEvents.end();
        });
    }

    std::vector<std::string> events() const
    {
        std::scoped_lock lock(mMutex);
        return mEvents;
    }

    std::vector<std::string> openedSources() const
    {
        std::scoped_lock lock(mMutex);
        return mOpenedSources;
    }

protected:
    void initService() override {}
    void deinitService() override {}

private:
    void recordEvent(std::string event)
    {
        {
            std::scoped_lock lock(mMutex);
            mEvents.push_back(std::move(event));
        }
        mChanged.notify_all();
    }

private:
    mutable std::mutex mMutex;
    std::condition_variable mChanged;
    std::vector<std::string> mEvents;
    std::vector<std::string> mOpenedSources;
    bool mBlockOpen{false};
    bool mOpenEntered{false};
};

struct MediaCameraViewModelFixture
{
    MediaCameraViewModelFixture()
        : coreFramework(ucf::framework::createCoreFramework())
        , mediaService(std::make_shared<ControllableMediaService>())
    {
        coreFramework->registerService<ucf::service::IMediaService>(mediaService);
        commonHeadFramework = commonHead::ICommonHeadFramework::createInstance(coreFramework);
        viewModel = commonHead::viewModels::impl::createMediaCameraViewModel(commonHeadFramework);
    }

    ucf::framework::ICoreFrameworkPtr coreFramework;
    std::shared_ptr<ControllableMediaService> mediaService;
    std::shared_ptr<commonHead::ICommonHeadFramework> commonHeadFramework;
    std::shared_ptr<commonHead::viewModels::IMediaCameraViewModel> viewModel;
};

class DirectoryCamera final : public ucf::service::model::ICameraEntry
{
public:
    explicit DirectoryCamera(int index) : mIndex(index) {}

    std::string getNodeId() const override { return "shared-camera"; }
    std::string getDisplayName() const override { return "Camera"; }
    ucf::service::model::CameraNodeStatus getNodeStatus() const override
    {
        return ucf::service::model::CameraNodeStatus::Active;
    }
    ucf::service::media::CameraSource getSource() const override
    {
        return ucf::service::media::LocalCameraSource{mIndex};
    }

private:
    int mIndex;
};

class TestCameraDirectoryService final : public ucf::service::fakes::FakeCameraDirectoryService
{
public:
    void invalidateDirectory()
    {
        fireNotification(&ucf::service::ICameraDirectoryServiceCallback::onCameraDirectoryInvalidated);
    }

    void publishReady()
    {
        fireNotification(&ucf::service::ICameraDirectoryServiceCallback::onCameraDirectoryReady);
    }
};

class CameraPreviewObserver final : public commonHead::viewModels::ICameraDirectoryViewModelCallback
{
public:
    explicit CameraPreviewObserver(commonHead::viewModels::IMediaCameraViewModel& preview) : mPreview(preview)
    {
    }

    void onCameraDirectoryReady() override { ++readyCount; }

    void onCameraDirectoryInvalidated() override
    {
        ++invalidatedCount;
        mPreview.closeCamera();
    }

    std::size_t readyCount{0};
    std::size_t invalidatedCount{0};

private:
    commonHead::viewModels::IMediaCameraViewModel& mPreview;
};

} // namespace

TEST_CASE("MediaCameraViewModel creator returns its public API", "[MediaCameraViewModel][Api]")
{
    auto viewModel = commonHead::viewModels::impl::createMediaCameraViewModel(
        commonHead::ICommonHeadFrameworkWptr{});

    REQUIRE(viewModel != nullptr);
    REQUIRE(viewModel->getViewModelName() == "MediaCameraViewModel");
    REQUIRE_FALSE(viewModel->isOpened());
}

TEST_CASE("MediaCameraViewModel exposes standalone camera source types", "[MediaCameraViewModel][Types]")
{
    using namespace commonHead::viewModels::model;

    CameraSource localSource = LocalCameraSource{3};
    REQUIRE(toDisplayString(localSource) == "local:3");

    CameraSource networkSource = NetworkCameraSource{"rtsp://camera", "tcp", 1000, 2000};
    REQUIRE(toDisplayString(networkSource) == "url:rtsp://camera");
}

TEST_CASE("MediaCameraViewModel exposes standalone video frame types", "[MediaCameraViewModel][Types]")
{
    using namespace commonHead::viewModels::model;

    VideoFrame emptyFrame;
    REQUIRE_FALSE(emptyFrame.isValid());

    VideoFrame frame{{1, 2, 3, 4}, 1, 1, 4, PixelFormat::RGBA8888};
    REQUIRE(frame.isValid());
    REQUIRE(frame.width == 1);
    REQUIRE(frame.height == 1);
    REQUIRE(frame.bytesPerLine == 4);
    REQUIRE(frame.format == PixelFormat::RGBA8888);

    REQUIRE_FALSE(VideoFrame{{1, 2, 3}, 1, 1, 0, PixelFormat::RGB888}.isValid());
    REQUIRE_FALSE(VideoFrame{{1, 2, 3}, 1, 1, -1, PixelFormat::RGB888}.isValid());
    REQUIRE_FALSE(VideoFrame{{1, 2, 3}, 2, 1, 3, PixelFormat::RGB888}.isValid());
    REQUIRE_FALSE(VideoFrame{{1, 2}, 1, 1, 3, PixelFormat::RGB888}.isValid());
    REQUIRE_FALSE(VideoFrame{{1, 2, 3}, 1, 1, 3, PixelFormat::Unknown}.isValid());
    REQUIRE(VideoFrame{{1, 2, 3, 0, 0, 0, 0, 0},
                       1,
                       2,
                       4,
                       PixelFormat::RGB888}.isValid());
}

TEST_CASE("MediaCameraViewModel reports an unavailable framework", "[MediaCameraViewModel][Api]")
{
    using namespace commonHead::viewModels;

    auto viewModel = impl::createMediaCameraViewModel(commonHead::ICommonHeadFrameworkWptr{});
    auto callback = std::make_shared<CapturingMediaCameraViewModelCallback>();
    viewModel->registerCallback(callback);

    viewModel->openCamera(model::LocalCameraSource{0});
    REQUIRE(callback->waitForOpenFailed());
    REQUIRE(callback->openFailedCount() == 1);
    REQUIRE_FALSE(viewModel->isOpened());

    viewModel->unRegisterCallback(callback);
}

TEST_CASE("MediaCameraViewModel cancels an in-flight open before capture starts", "[MediaCameraViewModel][Concurrency]")
{
    MediaCameraViewModelFixture fixture;
    auto callback = std::make_shared<CapturingMediaCameraViewModelCallback>();
    fixture.viewModel->registerCallback(callback);
    fixture.mediaService->blockOpen();

    fixture.viewModel->openCamera(commonHead::viewModels::model::LocalCameraSource{0});
    REQUIRE(fixture.mediaService->waitForOpenEntered());

    fixture.viewModel->closeCamera();
    fixture.mediaService->allowOpen();

    REQUIRE(fixture.mediaService->waitForEvent("release"));
    const auto events = fixture.mediaService->events();
    REQUIRE(std::find(events.begin(), events.end(), "start") == events.end());
    REQUIRE(callback->openFailedCount() == 0);
    REQUIRE_FALSE(fixture.viewModel->isOpened());
}

TEST_CASE("MediaCameraViewModel ignores a duplicate open request", "[MediaCameraViewModel][Concurrency]")
{
    MediaCameraViewModelFixture fixture;
    fixture.mediaService->blockOpen();

    fixture.viewModel->openCamera(commonHead::viewModels::model::LocalCameraSource{0});
    REQUIRE(fixture.mediaService->waitForOpenEntered());
    fixture.viewModel->openCamera(commonHead::viewModels::model::LocalCameraSource{1});

    fixture.mediaService->allowOpen();
    REQUIRE(fixture.mediaService->waitForEvent("start"));
    fixture.viewModel->closeCamera();
    REQUIRE(fixture.mediaService->waitForEvent("release"));

    const auto events = fixture.mediaService->events();
    REQUIRE(std::count(events.begin(), events.end(), "open") == 1);
    REQUIRE(std::count(events.begin(), events.end(), "start") == 1);
    REQUIRE(std::count(events.begin(), events.end(), "release") == 1);
}

TEST_CASE("MediaCameraViewModel closes capture before releasing the camera", "[MediaCameraViewModel][Lifecycle]")
{
    MediaCameraViewModelFixture fixture;

    fixture.viewModel->openCamera(commonHead::viewModels::model::LocalCameraSource{0});
    REQUIRE(fixture.mediaService->waitForEvent("start"));

    fixture.viewModel->closeCamera();
    fixture.viewModel->closeCamera();
    REQUIRE(fixture.mediaService->waitForEvent("release"));

    fixture.viewModel.reset();
    const auto events = fixture.mediaService->events();
    const auto stop = std::find(events.begin(), events.end(), "stop");
    const auto release = std::find(events.begin(), events.end(), "release");
    REQUIRE(stop != events.end());
    REQUIRE(release != events.end());
    REQUIRE(stop < release);
    REQUIRE(std::count(events.begin(), events.end(), "release") == 1);
}

TEST_CASE("MediaCameraViewModel destructor closes an active session", "[MediaCameraViewModel][Lifecycle]")
{
    MediaCameraViewModelFixture fixture;

    fixture.viewModel->openCamera(commonHead::viewModels::model::LocalCameraSource{0});
    REQUIRE(fixture.mediaService->waitForEvent("start"));

    fixture.viewModel.reset();
    REQUIRE(fixture.mediaService->waitForEvent("release"));

    const auto events = fixture.mediaService->events();
    const auto stop = std::find(events.begin(), events.end(), "stop");
    const auto release = std::find(events.begin(), events.end(), "release");
    REQUIRE(stop != events.end());
    REQUIRE(release != events.end());
    REQUIRE(stop < release);
}

TEST_CASE("Directory invalidation cancels a pending preview when the next account reuses its camera ID",
          "[MediaCameraViewModel][CameraDirectoryViewModel][Concurrency]")
{
    using namespace commonHead::viewModels;

    MediaCameraViewModelFixture fixture;
    const auto service = std::make_shared<TestCameraDirectoryService>();
    ucf::service::model::ICameraEntryPtr camera = std::make_shared<DirectoryCamera>(3);
    ALLOW_CALL(*service, isCameraDirectoryReady()).LR_RETURN(camera != nullptr);
    ALLOW_CALL(*service, getCameraGroups()).RETURN(ucf::service::model::CameraGroupArray{});
    ALLOW_CALL(*service, getCameras()).LR_RETURN(ucf::service::model::CameraEntryArray{camera});
    ALLOW_CALL(*service, getCameraRelations()).RETURN(ucf::service::model::CameraDirectoryRelationArray{});
    ALLOW_CALL(*service, getCamera("shared-camera")).LR_RETURN(camera);
    fixture.coreFramework->registerService<ucf::service::ICameraDirectoryService>(service);

    const auto directory = impl::createCameraDirectoryViewModel(fixture.commonHeadFramework);
    const auto observer = std::make_shared<CameraPreviewObserver>(*fixture.viewModel);
    directory->registerCallback(observer);
    directory->initViewModel();
    directory->selectCamera("shared-camera");
    const auto sourceA = directory->getCameraSource("shared-camera");
    REQUIRE(sourceA);
    REQUIRE(directory->getCurrentCameraId() == "shared-camera");
    const auto generationA = directory->getDirectoryGeneration();
    REQUIRE(observer->readyCount == 1);

    struct UnblockOpen
    {
        ControllableMediaService& media;
        ~UnblockOpen() { media.allowOpen(); }
    } unblockOpen{*fixture.mediaService};
    fixture.mediaService->blockOpen();
    fixture.viewModel->openCamera(*sourceA);
    REQUIRE(fixture.mediaService->waitForOpenEntered());

    camera.reset();
    service->invalidateDirectory();
    CHECK(observer->invalidatedCount == 1);
    CHECK_FALSE(directory->isCameraDirectoryReady());
    CHECK(directory->getCurrentCameraId().empty());
    CHECK(directory->getDirectoryGeneration() != generationA);

    camera = std::make_shared<DirectoryCamera>(7);
    service->publishReady();
    CHECK(observer->readyCount == 2);
    CHECK(directory->isCameraDirectoryReady());
    CHECK(directory->getCurrentCameraId().empty());
    CHECK(directory->getDirectoryGeneration() != generationA);
    const auto sourceB = directory->getCameraSource("shared-camera");

    fixture.mediaService->allowOpen();
    REQUIRE(fixture.mediaService->waitForEvent("release"));
    REQUIRE(sourceB);
    const std::vector<std::string> eventsBeforeSelectingB{"open", "release"};
    CHECK(fixture.mediaService->events() == eventsBeforeSelectingB);
    CHECK_FALSE(fixture.viewModel->isOpened());

    directory->selectCamera("shared-camera");
    fixture.viewModel->openCamera(*sourceB);
    REQUIRE(fixture.mediaService->waitForEvent("start"));
    directory->unRegisterCallback(observer);
    fixture.viewModel.reset();

    const std::vector<std::string> expectedEvents{"open", "release", "open", "start", "stop", "release"};
    CHECK(fixture.mediaService->events() == expectedEvents);
    const std::vector<std::string> expectedSources{"local:3", "local:7"};
    CHECK(fixture.mediaService->openedSources() == expectedSources);
}
