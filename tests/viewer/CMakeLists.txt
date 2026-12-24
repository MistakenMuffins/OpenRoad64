# The parts of the viewer that need no window. The rest is tested by viewer_test.cpp, which is built with the program.
function(add_viewer_test name)
    add_port_test(${name} assets core)
    target_sources(${name} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../src/viewer/${ARGV1})
endfunction()
add_viewer_test(asset_list_test asset_list.cpp)
add_viewer_test(viewer_camera_test viewer_camera.cpp)
target_compile_definitions(asset_list_test PRIVATE PORT_FOLDER="${CMAKE_CURRENT_SOURCE_DIR}/../..")
