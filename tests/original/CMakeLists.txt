# Runs the original's machine code to compare our physics with it: docs/physics.md. Needs the player's
# ROM (OR64_TEST_ROM) and a built decomp; without them the tests are skipped. Never part of the game.
set(RR64_DECOMP_DIR "" CACHE PATH "The Road Rash 64 decomp, https://github.com/MistakenMuffins/RR64_Decomp; without it the comparisons with it are left out")
set(OR64_TEST_ROM "" CACHE FILEPATH "Road Rash 64 (USA), to test the assets with")

if(NOT EXISTS ${RR64_DECOMP_DIR}/include/constants.h OR NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang" OR
   NOT CMAKE_SYSTEM_PROCESSOR MATCHES "AMD64|x86_64")
    message(STATUS "The tests against the original need the decomp, Clang and an x64 processor: left out")
    return()
endif()

# Compares layout.inc with the decomp's headers. For a 32-bit processor, so it is never linked.
add_library(original_layout_check OBJECT layout_check.c)
target_include_directories(original_layout_check PRIVATE ${RR64_DECOMP_DIR}/include ${RR64_DECOMP_DIR}/src)
target_compile_options(original_layout_check PRIVATE --target=i686-pc-windows-msvc -w)

add_library(original_game STATIC calls.cpp console.cpp cpu.cpp game_memory.cpp program.cpp race.cpp rsp.cpp)
target_include_directories(original_game PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} PRIVATE ${RR64_DECOMP_DIR}/include)
target_link_libraries(original_game PUBLIC assets game)
target_compile_definitions(original_game PRIVATE
    TEST_ROM="${OR64_TEST_ROM}"
    TEST_ELF="${RR64_DECOMP_DIR}/build/roadrash64.elf"
    TEST_NAMES="${RR64_DECOMP_DIR}/symbols/names.txt"
    _CRT_SECURE_NO_WARNINGS)
target_compile_options(original_game PRIVATE -msse4.1)
if(MSVC)
    target_compile_options(original_game PRIVATE /W4 /utf-8)
endif()
add_dependencies(original_game original_layout_check)

foreach(test bike_bugs_off_test bike_calls_test bike_contacts_calls_test bike_controls_calls_test bike_step_calls_test
        body_calls_test bugs_off_test collide_calls_test collisions_calls_test computer_riders_test forces_bugs_off_test
        forces_calls_test ground_calls_test maths_test path_test people_calls_test race_calls_test race_hand_test race_sounds_test
        race_start_test races_test rider_calls_test sound_calls_test traffic_calls_test whole_ride_test)
    add_port_test(${test} original_game)
    set_tests_properties(${test} PROPERTIES SKIP_REGULAR_EXPRESSION "skipped: no ROM" PROCESSORS 8)
endforeach()
foreach(test collide_calls_test collisions_calls_test people_calls_test traffic_calls_test)
    target_sources(${test} PRIVATE collision_setups.cpp)
    target_include_directories(${test} PRIVATE ${RR64_DECOMP_DIR}/include)
endforeach()
target_link_libraries(race_sounds_test PRIVATE race_sound)
target_link_libraries(sound_calls_test PRIVATE audio)
# Reads the original's buttons.
target_include_directories(bike_controls_calls_test PRIVATE ${RR64_DECOMP_DIR}/include)
target_include_directories(computer_riders_test PRIVATE ${RR64_DECOMP_DIR}/include)
target_include_directories(race_sounds_test PRIVATE ${RR64_DECOMP_DIR}/include)
target_sources(whole_ride_test PRIVATE scenery_hits.cpp)
target_include_directories(whole_ride_test PRIVATE ${RR64_DECOMP_DIR}/include)
