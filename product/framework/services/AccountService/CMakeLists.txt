include(BuildModule)

BuildModule(
    STATIC_LIB
    NO_INSTALL
    MODULE_NAME AccountServiceImpl
    IDE_FOLDER framework/services
    TARGET_SOURCE_PRIVATE src/AccountManager.h src/AccountManager.cpp
    TARGET_INCLUDE_DIRECTORIES_BUILD_INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/src
    TARGET_ADD_LINK_LIBRARY_PUBLIC DataWarehouseServiceApi
    TARGET_ADD_LINK_LIBRARY_PRIVATE DataWarehouseSchema FilePathUtils UUIDUtils
)
