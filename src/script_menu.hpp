// Shows the menu that a script has open (mods/ui_scripts.hpp) in one window, with mouse, keyboard and gamepad. If the
// script fails there are a few rows of our own instead, so that nobody gets stuck.
#pragma once

#include <map>
#include <string>
#include <utility>
#include <vector>

#include "game_ui.hpp"
#include "menu_input.hpp"
#include "menu_list.hpp"
#include "menu_painter.hpp"

class ScriptMenu {
public:
    // `fallback`: rows for a menu whose script fails, by its ID. Any other gets one that goes back.
    ScriptMenu(GameUi& ui, MenuPlace& place, std::map<std::string, std::vector<MenuRow>> fallback)
        : m_ui(ui), m_place(place), m_fallback(std::move(fallback)) {}
    ~ScriptMenu();
    ScriptMenu(const ScriptMenu&) = delete;
    ScriptMenu& operator=(const ScriptMenu&) = delete;

    SDL_JoystickID deviceInUse() const { return m_input.deviceInUse(); }
    bool isOpen() const { return !m_ui.scripts().openMenus().empty(); }
    void setTime(Uint64 now_ns) { m_now_ns = now_ns; }  // before each picture, for UiMenu::wait
    void handleEvent(const SDL_Event& event);
    void draw(MenuPainter& painter);
    void select(const std::string& key);  // a row of the open menu
    void showMessage(const std::string& message);
    // Keys only become text while a row for text is selected. Comes by itself after each event; call it for a menu that
    // opens without one.
    void listenForText();
    MenuPlace& place() { return m_place; }

    // For the test. Rectangles are in layout units.
    std::vector<MenuRow> rows();
    int selectedRow();
    SDL_FRect rowRect(int row);
    SDL_FRect valueRect(int row);
    SDL_FRect closeRect() const;  // of a page

private:
    // The open menu as its script has it right now.
    struct Shown {
        std::string id;
        UiMenu menu;
        std::vector<UiRow> script_rows;  // none if it failed
        std::vector<MenuRow> rows;
    };
    Shown look();
    void placeList(const Shown& shown);
    void tellSelected(const Shown& shown);
    float inset() const;  // to the left end of a page
    bool typeInto(const UiRow& row, const SDL_Event& event);
    void paste(const UiRow& row);
    void setText(const UiRow& row, std::string text);
    void goBack(const std::string& id);
    bool isWaiting(const UiMenu& menu) const;
    void handleMouse(const Shown& shown, const SDL_Event& event);
    bool pointAtClose(const Shown& shown, SDL_FPoint mouse);
    bool goOnFromMouse(const Shown& shown, const MenuPress& press, const SDL_Event& event);

    GameUi& m_ui;
    MenuPlace& m_place;
    std::map<std::string, std::vector<MenuRow>> m_fallback;
    MenuList m_list;
    MenuInput m_input;
    int m_number = 0;     // UiScripts::OpenMenu::number of the one that was shown last
    Uint64 m_now_ns = 0, m_opened_ns = 0;
    std::string m_message;
    bool m_points_at_close = false;
};
