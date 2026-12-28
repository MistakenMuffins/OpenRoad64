# Nobody hears these: they render into memory, and the device is SDL's dummy.
set(OR64_TEST_ROM "" CACHE FILEPATH "Road Rash 64 (USA), to test the assets with")

add_port_test(mixer_test audio)
add_port_test(vorbis_test audio)
add_port_test(sound_rom_test audio)
target_compile_definitions(sound_rom_test PRIVATE TEST_ROM="${OR64_TEST_ROM}")
set_tests_properties(sound_rom_test PROPERTIES SKIP_REGULAR_EXPRESSION "skipped: no ROM")

if(NOT TARGET sound_output)
    return()
endif()
if(NOT TARGET SDL3::SDL3)
    find_package(SDL3 CONFIG REQUIRED)  # found by the output, but only known in its folder
endif()
add_port_test(sound_output_test sound_output)
add_custom_command(TARGET sound_output_test POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:SDL3::SDL3> $<TARGET_FILE_DIR:sound_output_test>)
