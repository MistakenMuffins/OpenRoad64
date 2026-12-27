# The Big Game without its pages: its settings, its rules and its saved games. Knows nothing of SDL, so that tests can use it.
add_library(big_game STATIC big_game_rules.cpp big_game_save.cpp big_game_settings.cpp)
target_include_directories(big_game PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_link_libraries(big_game PUBLIC core game)
if(MSVC)
    target_compile_options(big_game PRIVATE /W4 /utf-8)
endif()
