foreach(name mod_test script_test talk_test sandbox_test ui_test)
    add_port_test(${name} mods)
    target_compile_definitions(${name} PRIVATE OR64_MODS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../../mods"
                                               OR64_MODDING_GUIDE="${CMAKE_CURRENT_SOURCE_DIR}/../../docs/modding.md")
endforeach()
