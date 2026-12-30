# The Vulkan renderer. Needs SDL 3 for the windows, and to build (never to play) glslc, the shader
# compiler from the Vulkan SDK. The compiled shaders become part of the program.
if(NOT TARGET SDL3::SDL3)
    find_package(SDL3 CONFIG QUIET)
endif()
if(NOT TARGET SDL3::SDL3)
    message(STATUS "The renderer is left out, as there is no SDL 3 here: give -DSDL3_DIR=<its cmake folder>")
    return()
endif()

find_program(OR64_GLSLC glslc HINTS $ENV{VULKAN_SDK}/Bin $ENV{VULKAN_SDK}/bin
             DOC "The shader compiler, from the Vulkan SDK (vulkan.lunarg.com)")
if(NOT OR64_GLSLC)
    message(FATAL_ERROR "glslc, the shader compiler, wasn't found. It is part of the Vulkan SDK (vulkan.lunarg.com). "
                        "Either install that, or give -DOR64_GLSLC=<path of glslc>. Players don't need it.")
endif()

set(SHADER_DIR ${CMAKE_CURRENT_BINARY_DIR}/shaders)
file(MAKE_DIRECTORY ${SHADER_DIR})
foreach(shader model.vert model.frag shadow.frag sprite.vert sprite.frag background.vert background.frag falling.vert falling.frag
        beam.vert beam.frag halo.vert halo.frag window_light.frag window_spread.frag window_glow.frag finish.vert finish.frag heat.frag overlay.vert overlay.frag)
    set(source ${CMAKE_CURRENT_SOURCE_DIR}/shaders/${shader})
    set(compiled ${SHADER_DIR}/${shader}.inc)
    # The .d file names the .glsl files that it includes.
    add_custom_command(OUTPUT ${compiled}
        COMMAND ${OR64_GLSLC} --target-env=vulkan1.3 -O -Werror -mfmt=num -MD -MF ${compiled}.d -MT ${compiled} -o ${compiled} ${source}
        MAIN_DEPENDENCY ${source}
        DEPFILE ${compiled}.d
        COMMENT "Compiling shader ${shader}"
        VERBATIM)
    list(APPEND compiled_shaders ${compiled})
endforeach()

add_library(render STATIC
    asset_upload.cpp gpu.cpp gpu_memory.cpp lamp_tiles.cpp model_store.cpp overlay.cpp pass_timer.cpp pipelines.cpp range_allocator.cpp renderer.cpp
    scene_drawer.cpp shadow_maps.cpp texture_store.cpp uploads.cpp view_images.cpp windows.cpp ${compiled_shaders})
target_include_directories(render PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${SHADER_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/../../third_party/vulkan)
target_link_libraries(render PUBLIC assets core debug_tools PRIVATE SDL3::SDL3)
if(MSVC)
    target_compile_options(render PRIVATE /W4 /utf-8)
    if(CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
        # Vulkan's structs have many fields that are meant to stay 0.
        target_compile_options(render PRIVATE -Wno-missing-designated-field-initializers)
    endif()
endif()
