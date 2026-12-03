find_package(Qt6 6.12 REQUIRED COMPONENTS Test)

add_executable(LogoutOffscreenTest LogoutOffscreenTest.cpp)
target_link_libraries(LogoutOffscreenTest PRIVATE
    MainUI
    AppVersionHeader
    FilePathUtils
    SystemUtils
    Sqlite3::Sqlite3
    Qt6::Quick
    Qt6::Test
)
set_target_properties(LogoutOffscreenTest PROPERTIES FOLDER main/test)
add_test(NAME UI.LogoutOffscreen COMMAND LogoutOffscreenTest)
set_tests_properties(UI.LogoutOffscreen PROPERTIES TIMEOUT 60)

if(APPLE)
    find_package(Qt6 6.12 REQUIRED COMPONENTS Network)
    add_executable(MiniAppIsolationTest MiniAppIsolationTest.cpp)
    target_link_libraries(MiniAppIsolationTest PRIVATE
        MainUI
        AppVersionHeader
        FilePathUtils
        SideBarViewModelTypes
        SystemUtils
        Sqlite3::Sqlite3
        Qt6::Network
        Qt6::Quick
        Qt6::Test
        Qt6::Widgets
    )
    set_target_properties(MiniAppIsolationTest PROPERTIES FOLDER main/test)
    add_test(NAME UI.MiniAppIsolation COMMAND MiniAppIsolationTest)
    set_tests_properties(UI.MiniAppIsolation PROPERTIES TIMEOUT 90 SKIP_RETURN_CODE 77)
endif()
