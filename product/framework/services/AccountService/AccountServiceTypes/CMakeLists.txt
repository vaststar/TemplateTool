include(BuildModule)

set(account_types_public_definitions)
set(account_types_private_definitions)
if (SERVICE_LIB_TYPE STREQUAL "STATIC_LIB")
    set(account_types_public_definitions ACCOUNT_SERVICE_TYPES_STATIC)
else()
    set(account_types_private_definitions ACCOUNT_SERVICE_TYPES_SHARED)
endif()

BuildModule(
    ${SERVICE_LIB_TYPE}
    MODULE_NAME AccountServiceTypes
    TARGET_SOURCE_HEADER_BASE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/include
    TARGET_SOURCE_PUBLIC_HEADER
        include/ucf/services/AccountService/AccountTypes.h
        include/ucf/services/AccountService/AccountServiceTypesExport.h
    TARGET_SOURCE_PRIVATE src/AccountTypes.cpp
    TARGET_INCLUDE_DIRECTORIES_BUILD_INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/include
    TARGET_INCLUDE_DIRECTORIES_INSTALL_INTERFACE include
    TARGET_PUBLIC_DEFINITIONS ${account_types_public_definitions}
    TARGET_PRIVATE_DEFINITIONS ${account_types_private_definitions}
    IDE_FOLDER framework/services
)
