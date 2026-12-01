include(BuildModule)

set(public_definitions)
set(private_definitions)
if (SERVICE_LIB_TYPE STREQUAL "STATIC_LIB")
    set(public_definitions ACCOUNT_SERVICE_IMPL_STATIC)
else()
    set(private_definitions ACCOUNT_SERVICE_IMPL_SHARED)
endif()

BuildModule(
    ${SERVICE_LIB_TYPE}
    MODULE_NAME AccountServiceImpl
    TARGET_SOURCE_HEADER_BASE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/include
    TARGET_SOURCE_PUBLIC_HEADER
        include/ucf/services/AccountService/AccountServiceCreator.h
        include/ucf/services/AccountService/AccountServiceImplExport.h
    TARGET_SOURCE_PRIVATE
        src/AccountService.h
        src/AccountService.cpp
        src/AccountManager.h
        src/AccountManager.cpp
        src/AccountDBAccess.h
        src/AccountDBAccess.cpp
    TARGET_ADD_LINK_LIBRARY_PUBLIC AccountServiceApi
    TARGET_ADD_LINK_LIBRARY_PRIVATE
        CoreFrameworkApi ClientInfoServiceApi DataWarehouseServiceApi DataWarehouseSchema
        FilePathUtils StringUtils UUIDUtils
    TARGET_INCLUDE_DIRECTORIES_BUILD_INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/include
    TARGET_INCLUDE_DIRECTORIES_INSTALL_INTERFACE include
    TARGET_PUBLIC_DEFINITIONS ${public_definitions}
    TARGET_PRIVATE_DEFINITIONS ${private_definitions}
    IDE_FOLDER framework/services
)
