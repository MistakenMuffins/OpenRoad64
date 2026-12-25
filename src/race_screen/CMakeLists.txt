# A race on the screen: windows, input, HUD, pause menu, and what moves the race on.
if(NOT TARGET launcher)
    return()  # built without the program, for the small tests
endif()
add_library(race_screen STATIC
    letter_pictures.cpp net_race.cpp overlay_painter.cpp race_driver.cpp race_input.cpp race_menu.cpp race_pictures.cpp race_screen.cpp race_window.cpp)
target_link_libraries(race_screen PUBLIC launcher race_view)
if(MSVC)
    target_compile_options(race_screen PRIVATE /W4 /utf-8)
endif()
