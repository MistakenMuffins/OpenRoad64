// A menu over a race, in one of its windows: the script's that is open (mods/base/menus/pause.lua and results.lua), or the
// settings, over that or alone.
#pragma once

#include <map>
#include <string>
#include <vector>

#include "menu/game_ui.hpp"
#include "menu/script_menu.hpp"
#include "menu/settings_menu.hpp"

class RaceMenu {
public:
    // All but the last two have to stay.
    RaceMenu(MenuPlace& place, GameUi& ui, Settings& settings, std::string settings_path, RaceChoices& choices, std::map<std::string, std::vector<MenuRow>> fallback);

    bool isOpen() const { return m_settings_menu.isOpen() || m_menu.isOpen(); }
    void openSettings() { openSettings(m_menu.deviceInUse()); }
    void openSettings(SDL_JoystickID device) { m_settings_menu.open(device, true); }  // with that one
    void listenForText() { m_menu.listenForText(); }
    void setTime(Uint64 now_ns) { m_menu.setTime(now_ns); }
    void handleEvent(const SDL_Event& event);
    void draw(MenuPainter& painter);

    MenuPlace& place() { return m_menu.place(); }
    SettingsMenu& settingsMenu() { return m_settings_menu; }

    // For the test. Rectangles are in layout units.
    std::vector<MenuRow> rows() { return m_menu.rows(); }
    SDL_FRect rowRect(int row) { return m_menu.rowRect(row); }
    SDL_FRect valueRect(int row) { return m_menu.valueRect(row); }

private:
    ScriptMenu m_menu;
    SettingsMenu m_settings_menu;
};
