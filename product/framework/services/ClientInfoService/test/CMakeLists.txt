add_subdirectory(fakes)
include(BuildUnitTestModule)

set(TARGET_SOURCE_FILES_PRIVATE
    ClientInfoServiceTests.cpp
)

BuildUnitTestModule(
    MODULE_NAME
        ClientInfoServiceTests
    TARGET_SOURCE
        ${TARGET_SOURCE_FILES_PRIVATE}
    TARGET_ADD_LINK_LIBRARY_PRIVATE
        AccountServiceImpl
        DataWarehouseSchema
        DataWarehouseServiceApi
        DataWarehouseServiceImpl
        ClientInfoServiceImpl
        CoreFrameworkApi
        FakeCoreFramework
        FilePathUtils
        SinkNotifier
    TARGET_INCLUDE_FOLDER
        .
        ../ClientInfoServiceImpl/src
    IDE_FOLDER
        framework/services/test
)
