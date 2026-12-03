include(BuildModule)

if (SERVICE_LIB_TYPE STREQUAL "STATIC_LIB")
    set(MODULE_PUBLIC_DEFINITIONS ACCOUNT_SERVICE_IMPL_STATIC)
else()
    set(MODULE_PRIVATE_DEFINITIONS ACCOUNT_SERVICE_IMPL_SHARED)
endif()

set(account_service_sources
    src/AccountAutoLoginNotificationSink.h
    src/AccountDBAccess.h
    src/AccountDBAccess.cpp
    src/AccountManager.h
    src/AccountManager.cpp
    src/AccountModel.h
    src/AccountModel.cpp
    src/AccountService.h
    src/AccountService.cpp
)

set(account_service_module_options
    IDE_FOLDER framework/services
    TARGET_SOURCE_HEADER_BASE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/include
    TARGET_SOURCE_PUBLIC_HEADER
        include/ucf/services/AccountService/AccountServiceCreator.h
        include/ucf/services/AccountService/AccountServiceImplExport.h
    TARGET_INCLUDE_DIRECTORIES_BUILD_INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/include
    TARGET_INCLUDE_DIRECTORIES_INSTALL_INTERFACE include
    TARGET_ADD_LINK_LIBRARY_PUBLIC AccountServiceApi
    TARGET_ADD_LINK_LIBRARY_PRIVATE
        ClientInfoServiceApi
        CoreFrameworkApi
        DataWarehouseServiceApi
        DataWarehouseSchema
        FilePathUtils
        ThreadPoolUtils
        UUIDUtils
)

BuildModule(
    ${SERVICE_LIB_TYPE}
    MODULE_NAME AccountServiceImpl
    ${account_service_module_options}
    TARGET_SOURCE_PRIVATE ${account_service_sources} src/AccountManagerAuthorization.cpp
    TARGET_PUBLIC_DEFINITIONS ${MODULE_PUBLIC_DEFINITIONS}
    TARGET_PRIVATE_DEFINITIONS ${MODULE_PRIVATE_DEFINITIONS}
)

# AccountServiceTests supplies its own AccountManager::verifyAutoLogin definition.
BuildModule(
    STATIC_LIB
    NO_INSTALL
    MODULE_NAME AccountServiceImplForTests
    ${account_service_module_options}
    TARGET_SOURCE_PRIVATE ${account_service_sources}
    TARGET_PUBLIC_DEFINITIONS ACCOUNT_SERVICE_IMPL_STATIC
)
