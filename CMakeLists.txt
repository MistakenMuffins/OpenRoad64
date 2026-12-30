cmake_minimum_required(VERSION 3.20)
# SDL's package for Visual Studio needs C to find out what processor this is for. With clang-cl for C++ it has to be clang-cl too.
if(NOT CMAKE_C_COMPILER AND CMAKE_CXX_COMPILER MATCHES "clang-cl")
    set(CMAKE_C_COMPILER ${CMAKE_CXX_COMPILER})
endif()
# The version is shown in the launcher and written in logs and crash reports.
project(OpenRoad64 VERSION 0.1.1 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# No folders of the PC that builds it end up in the program: Lua's and sol2's messages name source files.
if(MSVC AND CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    file(TO_NATIVE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/" OR64_NATIVE_SOURCE)
    add_compile_options("$<$<COMPILE_LANGUAGE:C,CXX>:/clang:-fmacro-prefix-map=${OR64_NATIVE_SOURCE}=>")
endif()

find_package(SDL3 REQUIRED CONFIG)

add_subdirectory(src/debug)  # has the switches OR64_DEV_TOOLS and OR64_CRASH_HANDLER
add_subdirectory(src/core)
add_subdirectory(src/discord)
add_subdirectory(src/updates)
add_subdirectory(src/assets)
add_subdirectory(src/render)

add_subdirectory(src/game)
add_subdirectory(src/audio)
add_subdirectory(src/race_sound)
add_subdirectory(src/mods)
add_subdirectory(src/worlds)
add_subdirectory(src/net)
add_subdirectory(src/replay)
add_subdirectory(src/big_game)
add_subdirectory(src/animation)
add_subdirectory(src/race_view)
add_subdirectory(src/settings)
add_subdirectory(src/program)
add_subdirectory(src/online)
add_subdirectory(src/importers)
add_subdirectory(src/menu)
add_subdirectory(src/launcher)
add_subdirectory(src/race_screen)
add_subdirectory(src/movements)
add_subdirectory(src/world_editor)
add_subdirectory(src/animation_maker)

add_executable(OpenRoad64 src/main.cpp)
target_link_libraries(OpenRoad64 PRIVATE launcher race_screen world_editor animation_maker)
set_target_properties(OpenRoad64 PROPERTIES WIN32_EXECUTABLE ON)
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

# The main game's menus, with pictures of them. It opens no window.
add_executable(menu_test tests/menu_test.cpp)
target_link_libraries(menu_test PRIVATE launcher)
target_compile_definitions(menu_test PRIVATE LANG_FOLDER="${CMAKE_CURRENT_SOURCE_DIR}/lang")

# Rides whole races. Only on a desktop that nobody looks at: it opens windows.
add_executable(ride_test tests/race_screen/ride_test.cpp)
target_link_libraries(ride_test PRIVATE race_screen world_editor animation_maker)
target_compile_definitions(ride_test PRIVATE PORT_FOLDER="${CMAKE_CURRENT_SOURCE_DIR}")

# The pages for mods in the settings, with pictures of them. It needs no ROM and shows no window.
add_executable(mod_menus_test tests/mod_menus_test.cpp)
target_link_libraries(mod_menus_test PRIVATE menu)
target_compile_definitions(mod_menus_test PRIVATE LANG_FOLDER="${CMAKE_CURRENT_SOURCE_DIR}/lang")

# Mods in whole races, on this PC and online. It needs no ROM and opens no window.
add_executable(mods_race_test tests/race_screen/mods_race_test.cpp tests/net/bad_network.cpp tests/net/session.cpp tests/net/test_scripts.cpp)
target_link_libraries(mods_race_test PRIVATE race_screen)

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
    foreach(target OpenRoad64 launcher_test menu_test mod_menus_test mods_race_test ride_test)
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
