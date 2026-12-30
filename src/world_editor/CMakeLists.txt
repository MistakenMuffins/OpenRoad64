# The World Editor: a view of the whole world, in which one puts props and draws roads for a mod.
if(NOT TARGET race_screen)
    return()  # built without the program, for the small tests
endif()
add_library(world_editor STATIC editor_camera.cpp editor_controls.cpp editor_panel.cpp glow_outline.cpp race_lines.cpp race_panel.cpp road_hooks.cpp world_editor.cpp)
target_link_libraries(world_editor PUBLIC race_screen worlds)
if(MSVC)
    target_compile_options(world_editor PRIVATE /W4 /utf-8)
endif()
