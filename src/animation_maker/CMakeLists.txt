# The Animation Maker: a rider or somebody on foot, for whom one makes movements for a mod.
if(NOT TARGET world_editor)
    return()  # built without the program, for the small tests
endif()
add_library(animation_maker STATIC animation_maker.cpp maker_panel.cpp posed_body.cpp)
target_link_libraries(animation_maker PUBLIC movements race_screen world_editor)
if(MSVC)
    target_compile_options(animation_maker PRIVATE /W4 /utf-8)
endif()
