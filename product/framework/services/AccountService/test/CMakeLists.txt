include(BuildUnitTestModule)

BuildUnitTestModule(
    MODULE_NAME AccountServiceTests
    TARGET_SOURCE AccountServiceTests.cpp
    TARGET_ADD_LINK_LIBRARY_PRIVATE
        AccountServiceImplForTests
        ClientInfoServiceImpl
        CoreFrameworkImpl
        DataWarehouseSchema
        DataWarehouseServiceImpl
        FakeClientInfoService
        FakeCoreFramework
        FilePathUtils
    TARGET_INCLUDE_FOLDER ../AccountServiceImpl/src
    IDE_FOLDER framework/services/test
)

BuildUnitTestModule(
    MODULE_NAME AccountServiceRestartTests
    TARGET_SOURCE AccountServiceRestartTests.cpp
    TARGET_ADD_LINK_LIBRARY_PRIVATE
        AccountServiceImpl
        ClientInfoServiceImpl
        CoreFrameworkImpl
        DataWarehouseSchema
        DataWarehouseServiceImpl
        FilePathUtils
    IDE_FOLDER framework/services/test
)
