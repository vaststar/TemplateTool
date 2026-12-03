include(BuildInterface)

BuildInterface(
    MODULE_NAME AccountServiceApi
    TARGET_SOURCE_HEADER_BASE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/include
    TARGET_SOURCE_PUBLIC_HEADER
        include/ucf/services/AccountService/IAccountService.h
        include/ucf/services/AccountService/IAccountServiceCallback.h
    TARGET_ADD_LINK_LIBRARY_PUBLIC
        AccountServiceTypes
        NotificationHelper
        ServiceDeclaration
    TARGET_INCLUDE_DIRECTORIES_BUILD_INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/include
    TARGET_INCLUDE_DIRECTORIES_INSTALL_INTERFACE include
    IDE_FOLDER framework/services
)
