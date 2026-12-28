# The renderer's tests draw into images or hidden windows: nothing appears on the screen. They need a
# graphics card, and find mistakes best with the Vulkan SDK's validation layer (VK_LAYER_PATH).
if(NOT TARGET render)
    return()
endif()
if(NOT TARGET SDL3::SDL3)
    find_package(SDL3 CONFIG REQUIRED)  # found by the renderer, but only known in its folder
endif()
set(OR64_TEST_ROM "" CACHE FILEPATH "Road Rash 64 (USA), to test the assets with")

function(add_render_test name)
    add_port_test(${name} render SDL3::SDL3)
    target_include_directories(${name} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../src/render)
    add_custom_command(TARGET ${name} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:SDL3::SDL3> $<TARGET_FILE_DIR:${name}>)
    # Two at a time would disturb each other's timing.
    set_tests_properties(${name} PROPERTIES RUN_SERIAL ON)
endfunction()

add_port_test(range_allocator_test render)
target_include_directories(range_allocator_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../src/render)
add_port_test(lamp_tiles_test render)
target_include_directories(lamp_tiles_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../src/render ${CMAKE_CURRENT_SOURCE_DIR}/../../third_party/vulkan)
add_render_test(render_image_test)
add_render_test(render_window_test)
add_render_test(render_world_test)
target_compile_definitions(render_world_test PRIVATE TEST_ROM="${OR64_TEST_ROM}")
set_tests_properties(render_world_test PROPERTIES SKIP_REGULAR_EXPRESSION "skipped: no ROM")

# Not a test: draws all models, and the original's scenes, for us to look at.
add_executable(render_pictures render_pictures.cpp)
target_link_libraries(render_pictures PRIVATE render SDL3::SDL3)
if(MSVC)
    target_compile_options(render_pictures PRIVATE /W4 /utf-8)
endif()
