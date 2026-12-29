# The host and the clients of a race, on one PC or many. Windows sockets are only in transport.cpp.
add_library(net STATIC
    client.cpp
    client_race.cpp
    game_search.cpp
    host.cpp
    host_thread.cpp
    light_delay.cpp
    link.cpp
    messages.cpp
    script_steps.cpp
    transport.cpp
    world_parts.cpp)
target_link_libraries(net PUBLIC assets game mods debug_tools)
if(WIN32)
    target_link_libraries(net PRIVATE ws2_32)
endif()
if(MSVC)
    target_compile_options(net PRIVATE /W4 /utf-8)
endif()
