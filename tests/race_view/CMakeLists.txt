# How a race is seen. The comparisons with the original need tests/original.
if(NOT TARGET race_view)
    return()
endif()
if(NOT TARGET SDL3::SDL3)
    find_package(SDL3 CONFIG REQUIRED)  # found by the renderer, but only known in its folder
endif()
function(add_view_test name)
    add_port_test(${name} race_view SDL3::SDL3 ${ARGN})
    add_custom_command(TARGET ${name} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:SDL3::SDL3> $<TARGET_FILE_DIR:${name}>)
endfunction()

add_view_test(race_view_test)
add_view_test(standing_vehicles_test)
target_compile_definitions(standing_vehicles_test PRIVATE TEST_ROM="${OR64_TEST_ROM}")
set_tests_properties(standing_vehicles_test PROPERTIES SKIP_REGULAR_EXPRESSION "skipped: no ROM")
if(TARGET original_game)
    foreach(test original_camera_test original_scene_test)
        add_view_test(${test} original_game)
        set_tests_properties(${test} PROPERTIES SKIP_REGULAR_EXPRESSION "skipped: no ROM" PROCESSORS 8)
    endforeach()
endif()

# Not tests: they draw races, for us to look at. race_pictures shows the original's, ride_pictures our own.
function(add_pictures name)
    add_executable(${name} ${name}.cpp)
    target_link_libraries(${name} PRIVATE race_view SDL3::SDL3 ${ARGN})
    if(MSVC)
        target_compile_options(${name} PRIVATE /W4 /utf-8)
    endif()
    add_custom_command(TARGET ${name} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:SDL3::SDL3> $<TARGET_FILE_DIR:${name}>)
endfunction()
add_pictures(ride_pictures)
add_pictures(ride_rates)
if(TARGET original_game)
    add_pictures(race_pictures original_game)
endif()
