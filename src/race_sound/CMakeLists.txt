# The sounds of a race: which ones, how loud and how high. It only looks at the race and never changes it.
add_library(race_sound STATIC car_sfx.cpp cue_sounds.cpp engine_sfx.cpp page_sounds.cpp other_engines.cpp race_sounds.cpp sfx.cpp)
target_include_directories(race_sound PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_link_libraries(race_sound PUBLIC assets audio game)
if(MSVC)
    target_compile_options(race_sound PRIVATE /W4 /utf-8)
endif()
