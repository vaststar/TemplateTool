include(BuildUnitTestModule)

BuildUnitTestModule(
    MODULE_NAME UrlUtilsTests
    TARGET_SOURCE UrlUtilsTests.cpp
    TARGET_ADD_LINK_LIBRARY_PRIVATE UrlUtils
    IDE_FOLDER framework/utilities/test
)
