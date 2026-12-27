add_port_test(animation_test animation)

# Compares with the original's own code, which runs in an interpreter: the folder of its sources (it
# has console.h) and the decomp's folder are given by hand, as neither belongs to the port.
set(OR64_ORIGINAL_DIR "" CACHE PATH "Sources of the interpreter that runs the original's code")
set(OR64_DECOMP_DIR "" CACHE PATH "The decomp, built")
if(OR64_ORIGINAL_DIR AND OR64_DECOMP_DIR AND OR64_TEST_ROM)
    add_port_test(original_poses_test animation)
    target_sources(original_poses_test PRIVATE
        ${OR64_ORIGINAL_DIR}/console.cpp ${OR64_ORIGINAL_DIR}/cpu.cpp ${OR64_ORIGINAL_DIR}/program.cpp)
    target_include_directories(original_poses_test PRIVATE ${OR64_ORIGINAL_DIR})
    target_compile_definitions(original_poses_test PRIVATE TEST_ROM="${OR64_TEST_ROM}" DECOMP_FOLDER="${OR64_DECOMP_DIR}/")
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        target_compile_options(original_poses_test PRIVATE -msse4.1)
    endif()
endif()

add_port_test(places_test animation)
target_compile_definitions(places_test PRIVATE TEST_ROM="${OR64_TEST_ROM}")
