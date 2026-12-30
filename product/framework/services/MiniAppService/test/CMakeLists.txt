add_subdirectory(fakes)
include(BuildUnitTestModule)

set(TARGET_SOURCE_FILES_PRIVATE
    MiniAppServiceTests.cpp
)

BuildUnitTestModule(
    MODULE_NAME
        MiniAppServiceTests
    TARGET_SOURCE
        ${TARGET_SOURCE_FILES_PRIVATE}
    TARGET_ADD_LINK_LIBRARY_PRIVATE
        MiniAppServiceImpl
        AccountServiceImpl
        ClientInfoServiceImpl
        CoreFrameworkApi
        CoreFrameworkImpl
        DataWarehouseSchema
        DataWarehouseServiceImpl
        FakeCoreFramework
        FilePathUtils
    TARGET_INCLUDE_FOLDER
        .
        ../../AccountService/test
    IDE_FOLDER
        framework/services/test
)
