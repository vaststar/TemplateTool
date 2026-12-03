include(BuildUnitTestModule)

BuildUnitTestModule(
    MODULE_NAME
        AccountViewModelTests
    TARGET_SOURCE
        AccountViewModelTests.cpp
    TARGET_ADD_LINK_LIBRARY_PRIVATE
        AccountServiceApi
        AccountViewModelApi
        CommonHeadFramework
        CoreFrameworkImpl
        ViewModelFactory
    IDE_FOLDER
        commonhead/viewmodels/test
)
