cmake_minimum_required(VERSION 3.20)
# The version is shown in the launcher and written in logs and crash reports.
project(OpenRoad64 VERSION 0.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(SDL3 REQUIRED CONFIG)

add_subdirectory(src/debug)  # has the switches OR64_DEV_TOOLS and OR64_CRASH_HANDLER
add_subdirectory(src/core)
add_subdirectory(src/assets)
add_subdirectory(src/render)

add_library(launcher STATIC
    src/controls.cpp
    src/crash_message.cpp
    src/drawing.cpp
    src/game_ui.cpp
    src/languages.cpp
    src/launcher.cpp
    src/menu_input.cpp
    src/menu_list.cpp
    src/menu_painter.cpp
    src/online_game.cpp
    src/online_ui.cpp
    src/picture_scene.cpp
    src/player_boxes.cpp
    src/race_choices.cpp
    src/race_page.cpp
    src/road_scene.cpp
    src/rom.cpp
    src/script_menu.cpp
    src/settings.cpp
    src/settings_menu.cpp
    src/vector_font.cpp)
target_include_directories(launcher PUBLIC src)
target_compile_definitions(launcher PUBLIC OR64_VERSION="${PROJECT_VERSION}")
target_link_libraries(launcher PUBLIC assets core debug_tools game mods net race_view render SDL3::SDL3)

add_executable(OpenRoad64 src/main.cpp)
target_link_libraries(OpenRoad64 PRIVATE launcher)
set_target_properties(OpenRoad64 PROPERTIES WIN32_EXECUTABLE ON)
add_subdirectory(src/game)
add_subdirectory(src/mods)
add_subdirectory(src/net)
add_subdirectory(src/animation)
add_subdirectory(src/race_view)
add_subdirectory(src/race_screen)
target_link_libraries(OpenRoad64 PRIVATE race_screen)
if(OR64_DEV_TOOLS)
    add_subdirectory(src/viewer)
    target_link_libraries(OpenRoad64 PRIVATE viewer)
    set(OR64_SOURCE_FOLDER ${CMAKE_CURRENT_SOURCE_DIR} CACHE PATH "The sources in which the viewer changes names")
    target_compile_definitions(OpenRoad64 PRIVATE OR64_SOURCE_FOLDER="${OR64_SOURCE_FOLDER}")
endif()
if(WIN32)
    # The program's icon; SDL gives the window the same one.
    enable_language(RC)
    target_sources(OpenRoad64 PRIVATE icon/icon.rc)
    set_source_files_properties(icon/icon.rc PROPERTIES OBJECT_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/icon/icon.ico)
endif()

add_executable(launcher_test tests/launcher_test.cpp)
target_link_libraries(launcher_test PRIVATE launcher)
target_compile_definitions(launcher_test PRIVATE LANG_FOLDER="${CMAKE_CURRENT_SOURCE_DIR}/lang"
                                                 OR64_MODDING_GUIDE="${CMAKE_CURRENT_SOURCE_DIR}/docs/modding.md")

# Rides whole races. Only on a desktop that nobody looks at: it opens windows.
add_executable(ride_test tests/race_screen/ride_test.cpp)
target_link_libraries(ride_test PRIVATE race_screen)
target_compile_definitions(ride_test PRIVATE PORT_FOLDER="${CMAKE_CURRENT_SOURCE_DIR}")

if(OR64_DEV_TOOLS)
    # Runs the whole viewer. Only on a desktop that nobody looks at: it opens windows.
    add_executable(viewer_test tests/viewer/viewer_test.cpp)
    target_link_libraries(viewer_test PRIVATE viewer)
    target_compile_definitions(viewer_test PRIVATE PORT_FOLDER="${CMAKE_CURRENT_SOURCE_DIR}")
    if(MSVC)
        target_compile_options(viewer_test PRIVATE /W4 /utf-8)
    endif()
endif()

if(MSVC)
    foreach(target launcher OpenRoad64 launcher_test ride_test)
        target_compile_options(${target} PRIVATE /W4 /utf-8)
    endforeach()
endif()

if(WIN32)
    add_custom_command(TARGET OpenRoad64 POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:SDL3::SDL3> $<TARGET_FILE_DIR:OpenRoad64>)
endif()

# Your own launcher pictures, the languages and the base mod, copied beside the program on every build. The example mods
# stay where they are: who wants one copies it.
add_custom_target(copy_art_and_languages ALL
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/art $<TARGET_FILE_DIR:OpenRoad64>/art
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/lang $<TARGET_FILE_DIR:OpenRoad64>/lang
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/mods/base $<TARGET_FILE_DIR:OpenRoad64>/mods/base)
