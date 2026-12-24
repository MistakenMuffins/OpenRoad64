# Log, checks, freeze watchdog and crash handler. Builds without the launcher.
cmake_minimum_required(VERSION 3.20)
project(OpenRoad64Debug LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Turn both off for the final build: the code then isn't compiled in at all.
option(OR64_DEV_TOOLS "Checks, freeze watchdog and debug-level log" ON)
option(OR64_CRASH_HANDLER "Crash reports and minidumps" ON)

find_package(Threads REQUIRED)

function(add_debug_tools name dev_tools crash_handler)
    add_library(${name} STATIC log.cpp platform_windows.cpp)
    if(dev_tools)
        target_sources(${name} PRIVATE check.cpp watchdog.cpp)
    endif()
    if(crash_handler)
        target_sources(${name} PRIVATE crash_windows.cpp)
    endif()
    if(dev_tools OR crash_handler)
        target_sources(${name} PRIVATE callstack_windows.cpp)
        target_link_libraries(${name} PRIVATE dbghelp)
    endif()
    target_compile_definitions(${name} PUBLIC
        OR64_DEV_TOOLS=$<BOOL:${dev_tools}> OR64_CRASH_HANDLER=$<BOOL:${crash_handler}>)
    target_include_directories(${name} PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
    target_link_libraries(${name} PUBLIC Threads::Threads)
    if(MSVC)
        target_compile_options(${name} PRIVATE /W4 /utf-8)
        # Release builds need a PDB too, for the names in call stacks. NOICF: the linker may not
        # merge functions with equal code, or a stack would show the wrong one's name.
        # PDBALTPATH: only the PDB's file name goes into the program, not the folder it was built in.
        target_compile_options(${name} PUBLIC /Zi)
        target_link_options(${name} PUBLIC /DEBUG /OPT:REF,NOICF /INCREMENTAL:NO /PDBALTPATH:%_PDB%)
    endif()
endfunction()

add_debug_tools(debug_tools ${OR64_DEV_TOOLS} ${OR64_CRASH_HANDLER})

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    set(TEST_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../../tests/debug)
    enable_testing()

    function(add_debug_test name source library)
        add_executable(${name} ${TEST_DIR}/${source})
        target_link_libraries(${name} PRIVATE ${library})
        if(MSVC)
            target_compile_options(${name} PRIVATE /W4 /utf-8)
        endif()
        add_test(NAME ${name} COMMAND ${name})
    endfunction()

    # The tests need the tools, whatever the options above say.
    add_debug_tools(debug_tools_on ON ON)
    add_debug_tools(debug_tools_off OFF OFF)
    add_debug_tools(debug_tools_dev_only ON OFF)
    add_debug_tools(debug_tools_crash_only OFF ON)
    add_debug_test(debug_test debug_test.cpp debug_tools_on)
    add_debug_test(crash_test crash_test.cpp debug_tools_on)
    target_link_libraries(crash_test PRIVATE dbghelp)  # to read the minidumps
    foreach(switches on off dev_only crash_only)
        add_debug_test(switches_${switches}_test switches_test.cpp debug_tools_${switches})
    endforeach()
endif()
