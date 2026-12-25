# The viewer for developers. The program only has it with OR64_DEV_TOOLS.
if(NOT TARGET menu)
    return()  # built without the program, for the small tests
endif()
add_library(viewer STATIC
    asset_list.cpp model_page.cpp rider_preview.cpp viewer.cpp viewer_camera.cpp viewer_ui.cpp viewer_window.cpp world_page.cpp)
target_link_libraries(viewer PUBLIC animation menu program settings)
if(MSVC)
    target_compile_options(viewer PRIVATE /W4 /utf-8)
endif()
