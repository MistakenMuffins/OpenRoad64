# The first screen, with the page before a race and the moving picture behind it.
add_library(launcher STATIC big_game_page.cpp launcher.cpp picture_scene.cpp race_page.cpp road_scene.cpp rom.cpp)
target_include_directories(launcher PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_link_libraries(launcher PUBLIC assets big_game core debug_tools game menu online program replay settings SDL3::SDL3)
if(MSVC)
    target_compile_options(launcher PRIVATE /W4 /utf-8)
endif()
