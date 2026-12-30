# How a race is seen: the cameras, and the riders in the renderer's scene. Uses only plain data of the
# renderer and one of its functions, so whoever links this needs the renderer too.
if(NOT TARGET render)
    return()
endif()
add_library(race_view STATIC
    daylight.cpp effects.cpp emitters.cpp figures.cpp fog_clouds.cpp free_look.cpp object_lights.cpp particles.cpp race_camera.cpp race_view.cpp rider_sight.cpp
    blinkers.cpp running_lights.cpp shown_things.cpp skid_marks.cpp standing_vehicles.cpp weather_show.cpp world_drawing.cpp)
target_include_directories(race_view PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_link_libraries(race_view PUBLIC animation assets core game render)
if(MSVC)
    target_compile_options(race_view PRIVATE /W4 /utf-8)
endif()
