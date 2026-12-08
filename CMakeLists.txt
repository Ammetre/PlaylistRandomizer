cmake_minimum_required(VERSION 3.16)
project(vlc_shuffler LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(PkgConfig REQUIRED)
pkg_check_modules(LIBVLC REQUIRED IMPORTED_TARGET libvlc)
find_package(Qt6 COMPONENTS Widgets QUIET)
if(Qt6_FOUND)
    set(QT_WIDGETS Qt6::Widgets)
else()
    find_package(Qt5 COMPONENTS Widgets REQUIRED)
    set(QT_WIDGETS Qt5::Widgets)
endif()

add_library(shuffler_core
    command_line.cpp
    segment_tree.cpp
    scheduler.cpp
    history.cpp
    playlist.cpp
    playlist_table.cpp
    player_window.cpp
    theme.cpp
)
target_include_directories(shuffler_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(shuffler_core PUBLIC ${QT_WIDGETS} PkgConfig::LIBVLC)
add_executable(vlc_shuffler main.cpp)
target_link_libraries(vlc_shuffler PRIVATE shuffler_core)

include(CTest)
if(BUILD_TESTING)
    add_executable(shuffler_tests tests/regression.cpp)
    target_link_libraries(shuffler_tests PRIVATE shuffler_core)
    add_test(NAME shuffler_regression COMMAND shuffler_tests)
    set_tests_properties(shuffler_regression PROPERTIES TIMEOUT 30 ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()
