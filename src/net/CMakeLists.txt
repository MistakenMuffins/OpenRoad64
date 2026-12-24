# The host and the clients of a race, on one PC or many. Windows sockets are only in transport.cpp.
add_library(net STATIC
    client.cpp
    client_race.cpp
    host.cpp
    host_thread.cpp
    link.cpp
    messages.cpp
    race_teller.cpp
    transport.cpp)
target_link_libraries(net PUBLIC game mods debug_tools)
if(WIN32)
    target_link_libraries(net PRIVATE ws2_32)
endif()
if(MSVC)
    target_compile_options(net PRIVATE /W4 /utf-8)
endif()
