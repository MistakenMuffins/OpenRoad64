set(RR64_DECOMP_DIR "P:/Decomps/RoadRash64" CACHE PATH "The Road Rash 64 decomp")

# The original C, straight from the decomp. Its warnings aren't ours to fix.
add_library(original STATIC
    ${RR64_DECOMP_DIR}/src/core/util.c
    ${RR64_DECOMP_DIR}/src/core/vec.c
    original_stubs.c)
target_include_directories(original PRIVATE ${RR64_DECOMP_DIR}/include ${RR64_DECOMP_DIR}/src)
target_compile_options(original PRIVATE -w)

add_port_test(vec_test game original)
add_port_test(random_test game original)
add_port_test(world_test game)
