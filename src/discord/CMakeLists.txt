# What friends see on Discord of the game. It talks to the Discord program on this PC, and to nothing else.
add_library(discord STATIC discord.cpp local_pipe.cpp)
target_include_directories(discord PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_link_libraries(discord PUBLIC core debug_tools)
if(MSVC)
    target_compile_options(discord PRIVATE /W4 /utf-8)
endif()
