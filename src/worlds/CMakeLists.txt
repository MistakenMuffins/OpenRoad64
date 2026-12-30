# What the World Editor adds to the world: its files, props and roads. It never changes the original's data on the disk.
add_library(worlds STATIC added_props.cpp added_world.cpp map_set.cpp joined_roads.cpp mod_map.cpp own_models.cpp race_route.cpp road_edges.cpp road_ground.cpp road_lamps.cpp road_looks.cpp road_maker.cpp road_mesh.cpp road_mouth.cpp world_edit.cpp world_file.cpp world_rays.cpp)
target_include_directories(worlds PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_link_libraries(worlds PUBLIC assets core debug_tools game mods)
if(MSVC)
    target_compile_options(worlds PRIVATE /W4 /utf-8)
endif()
