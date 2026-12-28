# The online game that the player hosts or has joined, and what scripts see of it.
add_library(online STATIC online_game.cpp online_ui.cpp)
target_include_directories(online PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_link_libraries(online PUBLIC core debug_tools game mods net settings worlds)
if(MSVC)
    target_compile_options(online PRIVATE /W4 /utf-8)
endif()
