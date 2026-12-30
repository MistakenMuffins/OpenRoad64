# Every menu, in the launcher and over a race: lettering, boxes, rows, keys and mouse. The settings, and the menus and the HUD
# that scripts make.
add_library(menu STATIC 
    game_font.cpp game_look.cpp game_ui.cpp import_pages.cpp input_labels.cpp menu_art.cpp menu_models.cpp model_picture.cpp menu_input.cpp menu_list.cpp menu_painter.cpp mod_pages.cpp player_tabs.cpp script_menu.cpp settings_menu.cpp true_type.cpp vector_font.cpp)
target_include_directories(menu PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
# Shown on the About page, and written in logs and crash reports.
target_compile_definitions(menu PUBLIC OR64_VERSION="${PROJECT_VERSION}")
target_link_libraries(menu PUBLIC assets core debug_tools discord importers mods online program settings updates SDL3::SDL3)
if(MSVC)
    target_compile_options(menu PRIVATE /W4 /utf-8)
endif()
