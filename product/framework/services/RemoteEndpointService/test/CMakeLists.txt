include(BuildUnitTestModule)

BuildUnitTestModule(
    MODULE_NAME RemoteEndpointServiceTests
    TARGET_SOURCE RemoteEndpointServiceTests.cpp
    TARGET_ADD_LINK_LIBRARY_PRIVATE
        CoreFrameworkImpl
        RemoteEndpointServiceImpl
    IDE_FOLDER framework/services/test
)
