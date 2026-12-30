# What the players choose and the program remembers: settings.txt, the controls and the next race.
add_library(settings STATIC controls.cpp mod_settings.cpp race_choices.cpp settings.cpp weather_kinds.cpp)
target_include_directories(settings PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_link_libraries(settings PUBLIC core debug_tools game mods race_view SDL3::SDL3)
if(MSVC)
    target_compile_options(settings PRIVATE /W4 /utf-8)
endif()
