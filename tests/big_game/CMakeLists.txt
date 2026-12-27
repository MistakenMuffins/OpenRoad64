add_port_test(big_game_test big_game)
target_compile_definitions(big_game_test PRIVATE BIG_GAME_FOLDER="${CMAKE_CURRENT_SOURCE_DIR}/../../mods/base/big_game")
