# A race on the screen: windows, input, HUD, pause menu, and what moves the race on.
if(NOT TARGET menu)
    return()  # built without the program, for the small tests
endif()
add_library(race_screen STATIC
    editor_floor.cpp object_editor.cpp debug_panel.cpp debug_rows.cpp letter_pictures.cpp net_race.cpp overlay_painter.cpp race_activity.cpp race_driver.cpp race_input.cpp race_menu.cpp race_pictures.cpp race_screen.cpp race_window.cpp replay_bar.cpp replay_race.cpp taken_from_view.cpp)
target_link_libraries(race_screen PUBLIC discord menu online program race_sound race_view replay settings)
if(MSVC)
    target_compile_options(race_screen PRIVATE /W4 /utf-8)
endif()
