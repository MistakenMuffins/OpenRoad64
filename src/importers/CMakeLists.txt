# Programs that turn the player's own copy of another game into ordinary mods. They are opened from the settings, and nothing of
# the race or of its engine knows them.
if(NOT TARGET SDL3::SDL3)
    find_package(SDL3 CONFIG REQUIRED)
endif()
add_library(importers STATIC
    glb_writer.cpp import_job.cpp importer.cpp pictures.cpp
    hit_and_run/cars.cpp hit_and_run/characters.cpp hit_and_run/game_disc.cpp hit_and_run/hit_and_run.cpp hit_and_run/level.cpp hit_and_run/pure3d.cpp hit_and_run/races.cpp hit_and_run/scene.cpp hit_and_run/sound_library.cpp hit_and_run/speech.cpp)
target_include_directories(importers PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_link_libraries(importers PUBLIC assets core debug_tools SDL3::SDL3)
if(MSVC)
    target_compile_options(importers PRIVATE /W4 /utf-8)
endif()
