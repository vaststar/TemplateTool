include(BuildUnitTestModule)

BuildUnitTestModule(
    MODULE_NAME AccountServiceTests
    TARGET_SOURCE AccountServiceTests.cpp
    TARGET_ADD_LINK_LIBRARY_PRIVATE
        AccountServiceImpl
        DataWarehouseServiceImpl
        DataWarehouseSchema
        FakeCoreFramework
        FakeClientInfoService
        FilePathUtils
        UUIDUtils
    TARGET_INCLUDE_FOLDER .
    IDE_FOLDER framework/services/test
)
