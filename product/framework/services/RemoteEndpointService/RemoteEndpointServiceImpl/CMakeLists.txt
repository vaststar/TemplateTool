include(BuildModule)

if (SERVICE_LIB_TYPE STREQUAL "STATIC_LIB")
    set(MODULE_PUBLIC_DEFINITIONS REMOTE_ENDPOINT_SERVICE_IMPL_STATIC)
else()
    set(MODULE_PRIVATE_DEFINITIONS REMOTE_ENDPOINT_SERVICE_IMPL_SHARED)
endif()

BuildModule(
    ${SERVICE_LIB_TYPE}
    MODULE_NAME RemoteEndpointServiceImpl
    TARGET_SOURCE_PRIVATE
        src/RemoteEndpointService.h
        src/RemoteEndpointService.cpp
        src/RemoteEndpointManager.h
        src/RemoteEndpointManager.cpp
    TARGET_SOURCE_HEADER_BASE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/include
    TARGET_SOURCE_PUBLIC_HEADER
        include/ucf/services/RemoteEndpointService/RemoteEndpointServiceCreator.h
        include/ucf/services/RemoteEndpointService/RemoteEndpointServiceImplExport.h
    TARGET_ADD_LINK_LIBRARY_PUBLIC RemoteEndpointServiceApi
    TARGET_ADD_LINK_LIBRARY_PRIVATE UrlUtils
    TARGET_INCLUDE_DIRECTORIES_BUILD_INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/include
    TARGET_INCLUDE_DIRECTORIES_INSTALL_INTERFACE include
    TARGET_PUBLIC_DEFINITIONS ${MODULE_PUBLIC_DEFINITIONS}
    TARGET_PRIVATE_DEFINITIONS ${MODULE_PRIVATE_DEFINITIONS}
    IDE_FOLDER framework/services
)
