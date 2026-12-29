add_port_test(world_parts_test net)
target_compile_definitions(world_parts_test PRIVATE TEST_ROM="${OR64_TEST_ROM}")

# Minutes of races on the ROM's tracks.
add_port_test(computer_races_test net assets)
target_compile_definitions(computer_races_test PRIVATE TEST_ROM="${OR64_TEST_ROM}")
set_tests_properties(computer_races_test PROPERTIES SKIP_REGULAR_EXPRESSION "skipped: no ROM" PROCESSORS 6)

# The ready-made tasks for riders, on the ROM's tracks.
add_port_test(tasks_test net assets)
target_compile_definitions(tasks_test PRIVATE TEST_ROM="${OR64_TEST_ROM}")
set_tests_properties(tasks_test PROPERTIES SKIP_REGULAR_EXPRESSION "skipped: no ROM" PROCESSORS 6)

add_library(net_test_tools STATIC bad_network.cpp session.cpp test_scripts.cpp)
target_link_libraries(net_test_tools PUBLIC net)
if(MSVC)
    target_compile_options(net_test_tools PRIVATE /W4 /utf-8)
endif()

add_port_test(race_test net_test_tools)
add_port_test(fight_test net_test_tools)
target_compile_definitions(fight_test PRIVATE TEST_ROM="${OR64_TEST_ROM}")
add_port_test(traffic_test net_test_tools)
target_compile_definitions(traffic_test PRIVATE TEST_ROM="${OR64_TEST_ROM}")
add_port_test(people_test net_test_tools)
target_compile_definitions(people_test PRIVATE TEST_ROM="${OR64_TEST_ROM}")
add_port_test(cpu_targets_test net_test_tools mods)
target_compile_definitions(cpu_targets_test PRIVATE TEST_ROM="${OR64_TEST_ROM}")
add_port_test(police_test net_test_tools)
target_compile_definitions(police_test PRIVATE TEST_ROM="${OR64_TEST_ROM}")
add_port_test(free_cars_test net_test_tools)
target_compile_definitions(free_cars_test PRIVATE TEST_ROM="${OR64_TEST_ROM}")
add_port_test(patrol_test net_test_tools)
target_compile_definitions(patrol_test PRIVATE TEST_ROM="${OR64_TEST_ROM}")
add_port_test(join_test net_test_tools)
add_port_test(lobby_test net_test_tools)
add_port_test(hostile_test net_test_tools)
target_link_libraries(hostile_test PRIVATE psapi)
add_port_test(host_thread_test net_test_tools)

# Sizes and times. Not a test: run it by hand.
add_executable(net_speed net_speed.cpp)
target_link_libraries(net_speed PRIVATE net_test_tools)
