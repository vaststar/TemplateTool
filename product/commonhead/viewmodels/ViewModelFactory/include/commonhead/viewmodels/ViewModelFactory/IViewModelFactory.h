#pragma once

#include <memory>

#include <commonhead/viewmodels/ViewModelFactory/ViewModelFactoryExport.h>

namespace commonHead{
    class ICommonHeadFramework;
    using ICommonHeadFrameworkWPtr = std::weak_ptr<ICommonHeadFramework>;
}

namespace commonHead::viewModels::model { enum class PermissionKind; }

namespace commonHead::viewModels{
    class IAppUIViewModel;
    class IAccountViewModel;
    class IClientInfoViewModel;
    class IPermissionViewModel;
    class IContactListViewModel;
    class IMainWindowViewModel;
    class IMediaCameraViewModel;
    class ICameraDirectoryViewModel;
    class IInvocationViewModel;
    class ISettingsViewModel;
    class ISideBarViewModel;
    class ITrayViewModel;
    class IStabilityViewModel;
    class IToolsViewModel;
    class IBase64ToolViewModel;
    class IJsonToolViewModel;
    class IUuidToolViewModel;
    class INetworkProxyViewModel;
    class IScreenshotViewModel;
    class IRecordingViewModel;
    class IUpgradeViewModel;
    class IMiniAppListViewModel;
    class IMiniAppRuntimeViewModel;
}

namespace commonHead::viewModels{
class VIEW_MODEL_FACTORY_API IViewModelFactory
{
public:
    IViewModelFactory() = default;
    IViewModelFactory(const IViewModelFactory&) = delete;
    IViewModelFactory(IViewModelFactory&&) = delete;
    IViewModelFactory& operator=(const IViewModelFactory&) = delete;
    IViewModelFactory& operator=(IViewModelFactory&&) = delete;
    virtual ~IViewModelFactory() = default;

public:
    [[nodiscard]] virtual std::shared_ptr<commonHead::viewModels::IAppUIViewModel> createAppUIViewModelInstance() const = 0;
    [[nodiscard]] virtual std::shared_ptr<commonHead::viewModels::IInvocationViewModel> createInvocationViewModelInstance() const = 0;
    [[nodiscard]] virtual std::shared_ptr<commonHead::viewModels::IClientInfoViewModel> createClientInfoViewModelInstance() const = 0;
    [[nodiscard]] virtual std::shared_ptr<commonHead::viewModels::IPermissionViewModel> createPermissionViewModelInstance(model::PermissionKind kind) const = 0;
    [[nodiscard]] virtual std::shared_ptr<commonHead::viewModels::IContactListViewModel> createContactListViewModelInstance() const = 0;
    [[nodiscard]] virtual std::shared_ptr<commonHead::viewModels::IMainWindowViewModel> createMainWindowViewModelInstance() const = 0;
    [[nodiscard]] virtual std::shared_ptr<commonHead::viewModels::IMediaCameraViewModel> createMediaCameraViewModelInstance() const = 0;
    [[nodiscard]] virtual std::shared_ptr<commonHead::viewModels::ICameraDirectoryViewModel> createCameraDirectoryViewModelInstance() const = 0;
    [[nodiscard]] virtual std::shared_ptr<commonHead::viewModels::ISettingsViewModel> createSettingsViewModelInstance() const = 0;
    [[nodiscard]] virtual std::shared_ptr<commonHead::viewModels::ISideBarViewModel> createSideBarViewModelInstance() const = 0;
    [[nodiscard]] virtual std::shared_ptr<commonHead::viewModels::ITrayViewModel> createTrayViewModelInstance() const = 0;
    [[nodiscard]] virtual std::shared_ptr<commonHead::viewModels::IStabilityViewModel> createStabilityViewModelInstance() const = 0;
    [[nodiscard]] virtual std::shared_ptr<commonHead::viewModels::IToolsViewModel> createToolsViewModelInstance() const = 0;
    [[nodiscard]] virtual std::shared_ptr<commonHead::viewModels::IBase64ToolViewModel> createBase64ToolViewModelInstance() const = 0;
    [[nodiscard]] virtual std::shared_ptr<commonHead::viewModels::IJsonToolViewModel> createJsonToolViewModelInstance() const = 0;
    [[nodiscard]] virtual std::shared_ptr<commonHead::viewModels::IUuidToolViewModel> createUuidToolViewModelInstance() const = 0;
    [[nodiscard]] virtual std::shared_ptr<commonHead::viewModels::INetworkProxyViewModel> createNetworkProxyViewModelInstance() const = 0;
    [[nodiscard]] virtual std::shared_ptr<commonHead::viewModels::IScreenshotViewModel> createScreenshotViewModelInstance() const = 0;
    [[nodiscard]] virtual std::shared_ptr<commonHead::viewModels::IRecordingViewModel> createRecordingViewModelInstance() const = 0;
    [[nodiscard]] virtual std::shared_ptr<commonHead::viewModels::IUpgradeViewModel> createUpgradeViewModelInstance() const = 0;
    [[nodiscard]] virtual std::shared_ptr<commonHead::viewModels::IMiniAppListViewModel> createMiniAppListViewModelInstance() const = 0;
    [[nodiscard]] virtual std::shared_ptr<commonHead::viewModels::IMiniAppRuntimeViewModel> createMiniAppRuntimeViewModelInstance() const = 0;
    [[nodiscard]] virtual std::shared_ptr<commonHead::viewModels::IAccountViewModel> createAccountViewModelInstance() const = 0;

public:
    static std::shared_ptr<IViewModelFactory> createInstance(commonHead::ICommonHeadFrameworkWPtr commonHeadFramework);
};
}
