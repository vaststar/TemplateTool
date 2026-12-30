find_package(Qt6 6.12 REQUIRED COMPONENTS Test)

add_executable(GuestEntryOffscreenTest GuestEntryOffscreenTest.cpp)
target_link_libraries(GuestEntryOffscreenTest PRIVATE
    MainUI
    AppVersionHeader
    FilePathUtils
    SystemUtils
    Sqlite3::Sqlite3
    Qt6::Quick
    Qt6::Test
)
set_target_properties(GuestEntryOffscreenTest PROPERTIES FOLDER main/test)
add_test(NAME UI.GuestEntryOffscreen COMMAND GuestEntryOffscreenTest)
add_test(NAME UI.GuestRestoreOffscreen COMMAND GuestEntryOffscreenTest)
add_test(NAME UI.GuestMissingDataOffscreen COMMAND GuestEntryOffscreenTest)
set_tests_properties(UI.GuestEntryOffscreen UI.GuestRestoreOffscreen UI.GuestMissingDataOffscreen PROPERTIES TIMEOUT 60)
set_tests_properties(UI.GuestRestoreOffscreen PROPERTIES ENVIRONMENT "TT_GUEST_TEST_SCENARIO=restore")
set_tests_properties(UI.GuestMissingDataOffscreen PROPERTIES ENVIRONMENT "TT_GUEST_TEST_SCENARIO=missing-data")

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
