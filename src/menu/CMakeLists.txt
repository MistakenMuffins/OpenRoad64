# Every menu, in the launcher and over a race: lettering, boxes, rows, keys and mouse. The settings, and the menus and the HUD
# that scripts make.
add_library(menu STATIC 
    game_ui.cpp input_labels.cpp menu_input.cpp menu_list.cpp menu_painter.cpp player_boxes.cpp script_menu.cpp settings_menu.cpp vector_font.cpp)
target_include_directories(menu PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
# Shown on the About page, and written in logs and crash reports.
target_compile_definitions(menu PUBLIC OR64_VERSION="${PROJECT_VERSION}")
target_link_libraries(menu PUBLIC core debug_tools mods online program settings SDL3::SDL3)
if(MSVC)
    target_compile_options(menu PRIVATE /W4 /utf-8)
endif()
