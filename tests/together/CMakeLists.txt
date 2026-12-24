add_port_test(together_test net_test_tools)
target_compile_definitions(together_test PRIVATE OR64_PORT_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../..")
