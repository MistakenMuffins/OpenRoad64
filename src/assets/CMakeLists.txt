# Turns the player's ROM into models, textures and tracks for the PC. Needs no launcher and no SDL.
add_library(assets STATIC
    animation.cpp
    animation_file.cpp
    asset_names.cpp
    assets.cpp
    buildings.cpp
    credits.cpp
    font.cpp
    fit_model.cpp
    glb.cpp
    inflated_size.cpp
    joints.cpp
    mod_assets.cpp
    model.cpp
    model_places.cpp
    model_pieces.cpp
    new_pictures.cpp
    ride_tuning.cpp
    rider_tables.cpp
    rom_data.cpp
    sound.cpp
    texture.cpp
    blinking_pictures.cpp
    texture_windows.cpp
    track.cpp
    world_map.cpp)
target_include_directories(assets PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_link_libraries(assets PUBLIC core debug_tools game)
if(MSVC)
    target_compile_options(assets PRIVATE /W4 /utf-8)
endif()
