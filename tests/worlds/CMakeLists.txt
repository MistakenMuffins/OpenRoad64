add_port_test(worlds_test worlds game)
add_port_test(worlds_rom_test worlds game)
target_compile_definitions(worlds_rom_test PRIVATE TEST_ROM="${OR64_TEST_ROM}")
set_tests_properties(worlds_rom_test PROPERTIES SKIP_REGULAR_EXPRESSION "skipped: no ROM")
