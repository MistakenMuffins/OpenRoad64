# What the launcher, the race and the viewer all need of the program: languages, the message after a crash, what can be heard,
# and the start of the drawing with the ROM.
add_library(program STATIC crash_message.cpp drawing.cpp game_sound.cpp languages.cpp mod_models.cpp mod_sounds.cpp object_files.cpp own_music.cpp replacements.cpp)
target_include_directories(program PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_link_libraries(program PUBLIC assets core debug_tools race_sound race_view render settings sound_output worlds)
if(MSVC)
    target_compile_options(program PRIVATE /W4 /utf-8)
endif()
