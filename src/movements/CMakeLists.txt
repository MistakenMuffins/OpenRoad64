# What the Animation Maker does with its files: changing keys, undo, and a mod's folder. It draws nothing.
add_library(movements STATIC movement_edit.cpp)
target_include_directories(movements PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_link_libraries(movements PUBLIC animation assets core debug_tools mods)
if(MSVC)
    target_compile_options(movements PRIVATE /W4 /utf-8)
endif()
