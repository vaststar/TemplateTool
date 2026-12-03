include(BuildModule)

set(MODULE_MODULE_NAME ViewModelFactory)
set(MODULE_IDE_FOLDER commonhead/viewmodels)

set(MODULE_HEADER_BASE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/include)

set(MODULE_HEADER_FILES #for include and install header
    include/commonhead/viewmodels/ViewModelFactory/ViewModelFactoryExport.h
    include/commonhead/viewmodels/ViewModelFactory/IViewModelFactory.h
)
set(MODULE_SOURCE_PRIVATE
    src/LoggerDefine.h
    src/ViewModelFactory.h
    src/ViewModelFactory.cpp
)
set(MODULE_DEPENDENCIES_PUBLIC)

set(MODULE_DEPENDENCIES_PRIVATE
    InvocationViewModelImpl
    ClientInfoViewModelImpl
    PermissionViewModelImpl
    AppUIViewModelImpl
    AccountViewModelImpl
    UpgradeViewModelImpl
    MainWindowViewModelImpl
    SideBarViewModelImpl
    TrayViewModelImpl
    SettingsViewModelImpl
    StabilityViewModelImpl
    Base64ToolViewModelImpl
    JsonToolViewModelImpl
    UuidToolViewModelImpl
    MediaCameraViewModelImpl
    CameraDirectoryViewModelImpl
    ContactListViewModelImpl
    MiniAppListViewModelImpl
    MiniAppRuntimeViewModelImpl
    ScreenshotViewModelImpl
    RecordingViewModelImpl
    NetworkProxyViewModelImpl
    ToolsViewModelImpl
    CommonHeadFramework
    LoggerUtils
)

set(MODULE_BUILD_INTERFACE_DIR ${MODULE_HEADER_BASE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/src)
set(MODULE_INSTALL_INTERFACE_DIR include)
set(MODULE_BUILD_PRIVATE_DIR src)

set(MODULE_PUBLIC_DEFINITIONS)
set(MODULE_PRIVATE_DEFINITIONS)
if (COMMONHEAD_LIB_TYPE STREQUAL "STATIC_LIB")
    set(MODULE_PUBLIC_DEFINITIONS VIEW_MODEL_FACTORY_STATIC)
else()
    set(MODULE_PRIVATE_DEFINITIONS VIEW_MODEL_FACTORY_SHARED)
endif()

BuildModule(
${COMMONHEAD_LIB_TYPE}
MODULE_NAME ${MODULE_MODULE_NAME}
TARGET_SOURCE_PRIVATE ${MODULE_SOURCE_PRIVATE}
TARGET_SOURCE_HEADER_BASE_DIR ${MODULE_HEADER_BASE_DIR}
TARGET_SOURCE_PUBLIC_HEADER ${MODULE_HEADER_FILES}
TARGET_ADD_LINK_LIBRARY_PRIVATE ${MODULE_DEPENDENCIES_PRIVATE}
TARGET_ADD_LINK_LIBRARY_PUBLIC ${MODULE_DEPENDENCIES_PUBLIC}
TARGET_INCLUDE_DIRECTORIES_BUILD_INTERFACE  ${MODULE_BUILD_INTERFACE_DIR}
TARGET_INCLUDE_DIRECTORIES_INSTALL_INTERFACE ${MODULE_INSTALL_INTERFACE_DIR}
TARGET_INCLUDE_DIRECTORIES_PRIVATE ${MODULE_BUILD_PRIVATE_DIR}
TARGET_PUBLIC_DEFINITIONS ${MODULE_PUBLIC_DEFINITIONS}
TARGET_PRIVATE_DEFINITIONS ${MODULE_PRIVATE_DEFINITIONS}
IDE_FOLDER ${MODULE_IDE_FOLDER}
)
