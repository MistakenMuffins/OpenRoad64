# What everything else builds on: lists, names, JSON and languages.
add_library(core STATIC json.cpp)
target_sources(core PRIVATE lang.cpp)
target_include_directories(core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_link_libraries(core PUBLIC debug_tools)  # for the log
if(MSVC)
    target_compile_options(core PRIVATE /W4 /utf-8)
endif()
