foreach(name mod_test script_test talk_test sandbox_test ui_test)
    add_port_test(${name} mods)
    target_compile_definitions(${name} PRIVATE OR64_MODS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../../mods"
                                               OR64_MODDING_GUIDE="${CMAKE_CURRENT_SOURCE_DIR}/../../docs/modding.md")
endforeach()

# Minutes of races on the ROM's tracks.
add_port_test(orders_test mods assets net)
target_compile_definitions(orders_test PRIVATE TEST_ROM="${OR64_TEST_ROM}")
set_tests_properties(orders_test PROPERTIES SKIP_REGULAR_EXPRESSION "skipped: no ROM")
