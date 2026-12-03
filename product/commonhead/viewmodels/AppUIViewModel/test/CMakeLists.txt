include(BuildUnitTestModule)

set(TARGET_SOURCE_FILES_PRIVATE
    AppUIViewModelTests.cpp
)

BuildUnitTestModule(
    MODULE_NAME
        AppUIViewModelTests
    TARGET_SOURCE
        ${TARGET_SOURCE_FILES_PRIVATE}
    TARGET_ADD_LINK_LIBRARY_PRIVATE
        AccountServiceImpl
        AccountViewModelImpl
        AppUIViewModelImpl
        ClientInfoServiceImpl
        CommonHeadFramework
        CoreFrameworkImpl
        DataWarehouseSchema
        DataWarehouseServiceImpl
        FilePathUtils
    TARGET_INCLUDE_FOLDER
        .
        ../../../../framework/services/AccountService/test
    IDE_FOLDER
        commonhead/viewmodels/test
)
