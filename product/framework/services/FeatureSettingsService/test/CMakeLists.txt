add_subdirectory(fakes)
include(BuildUnitTestModule)

set(TARGET_SOURCE_FILES_PRIVATE
    FeatureSettingsServiceTests.cpp
)

BuildUnitTestModule(
    MODULE_NAME
        FeatureSettingsServiceTests
    TARGET_SOURCE
        ${TARGET_SOURCE_FILES_PRIVATE}
    TARGET_ADD_LINK_LIBRARY_PRIVATE
        AccountServiceImpl
        ClientInfoServiceImpl
        CoreFrameworkApi
        CoreFrameworkImpl
        DataWarehouseSchema
        DataWarehouseServiceApi
        DataWarehouseServiceImpl
        FakeCoreFramework
        FeatureSettingsServiceImpl
    TARGET_INCLUDE_FOLDER
        .
        ../../AccountService/test
    IDE_FOLDER
        framework/services/test
)
