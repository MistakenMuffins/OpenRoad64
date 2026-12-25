// The menu of a race: go on, begin again, move the camera, change the settings, leave.
#pragma once

#include <optional>
#include <string>
#include <vector>

#include "menu_input.hpp"
#include "menu_list.hpp"
#include "race_view/race_camera.hpp"
#include "settings_menu.hpp"

enum class RaceWish { NONE, GO_ON, RESTART, LEAVE, QUIT };

class RaceMenu {
public:
    // It is shown in `place`, and moves `camera`. `can_stop`: whether the race stands still meanwhile.
    RaceMenu(MenuPlace& place, RaceCamera& camera, Settings& settings, std::string settings_path, bool can_stop, bool can_restart);

    void handleEvent(const SDL_Event& event);
    RaceWish takeWish() { return std::exchange(m_wish, RaceWish::NONE); }
    void draw(MenuPainter& painter);

    bool isMovingCamera() const { return m_page == Page::CAMERA; }
    MenuPlace& place() { return m_place; }

    // For the test. Rectangles are in layout units.
    std::vector<MenuRow> rows();
    SDL_FRect rowRect(int row) { placeList(); return m_list.rowRect(row); }
    SDL_FRect valueRect(int row) { placeList(); return m_list.valueRect(row); }
    SettingsMenu& settingsMenu() { return m_settings_menu; }

private:
    enum class Page { FIRST, CAMERA };
    void openPage(Page page, int row);
    void placeList();

    MenuPlace& m_place;
    RaceCamera& m_camera;
    Settings& m_settings;
    SettingsMenu m_settings_menu;
    bool m_can_stop;
    bool m_can_restart;
    Page m_page = Page::FIRST;
    MenuList m_list;
    MenuInput m_input;
    RaceWish m_wish = RaceWish::NONE;
};
