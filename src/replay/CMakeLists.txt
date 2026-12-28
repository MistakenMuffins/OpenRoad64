# Whole races, kept to be watched again.
add_library(replay STATIC highlights.cpp replay.cpp replay_file.cpp)
target_include_directories(replay PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_link_libraries(replay PUBLIC assets game mods net debug_tools)
if(MSVC)
    target_compile_options(replay PRIVATE /W4 /utf-8)
endif()
