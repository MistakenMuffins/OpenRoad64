set(RR64_DECOMP_DIR "" CACHE PATH "The Road Rash 64 decomp, https://github.com/MistakenMuffins/RR64_Decomp; without it the comparisons with it are left out")

# The original C, straight from the decomp. Its warnings aren't ours to fix.
if(EXISTS ${RR64_DECOMP_DIR}/src/core/vec.c)
    add_library(original STATIC
        ${RR64_DECOMP_DIR}/src/core/util.c
        ${RR64_DECOMP_DIR}/src/core/vec.c
        original_stubs.c)
    target_include_directories(original PRIVATE ${RR64_DECOMP_DIR}/include ${RR64_DECOMP_DIR}/src)
    target_compile_options(original PRIVATE -w)
    add_port_test(vec_test game original)
    add_port_test(random_test game original)
else()
    message(STATUS "vec_test and random_test need the decomp: left out")
endif()

add_port_test(world_test game)
add_port_test(original_bugs_test game)
add_port_test(many_riders_test game)
add_port_test(race_course_test game)
add_port_test(road_height_test game)
add_port_test(race_step_test assets game)
target_compile_definitions(race_step_test PRIVATE TEST_ROM="${OR64_TEST_ROM}")
add_port_test(start_grid_test assets game)
target_compile_definitions(start_grid_test PRIVATE TEST_ROM="${OR64_TEST_ROM}")
