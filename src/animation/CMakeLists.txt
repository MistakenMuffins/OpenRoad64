# Poses riders and bikes for the renderer. Uses only the scene's plain data of it, so tests need no Vulkan.
add_library(animation STATIC made_animation.cpp moving_parts.cpp pose.cpp rider_animation.cpp standing_body.cpp)
target_include_directories(animation PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
# From the game it also gets the switch that keeps results the same as the original's.
target_link_libraries(animation PUBLIC assets core game)
if(MSVC)
    target_compile_options(animation PRIVATE /W4 /utf-8)
endif()
