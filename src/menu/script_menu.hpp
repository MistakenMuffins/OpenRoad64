// Shows the menu that a script has open (mods/ui_scripts.hpp) in one window, with mouse, keyboard and gamepad. If the
// script fails there are a few rows of our own instead, so that nobody gets stuck.
#pragma once

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "game_look.hpp"
#include "game_ui.hpp"
#include "menu_art.hpp"
#include "menu_input.hpp"
#include "menu_list.hpp"
#include "menu_painter.hpp"

class ScriptMenu {
public:
    // `fallback`: rows for a menu whose script fails, by its ID. Any other gets one that goes back.
    // Menus with Look.GAME get their pictures and letters from `art`, if there is one.
    ScriptMenu(GameUi& ui, MenuPlace& place, std::map<std::string, std::vector<MenuRow>> fallback, const MenuArt* art = nullptr)
        : m_ui(ui), m_place(place), m_fallback(std::move(fallback)), m_art(art) {}
    ~ScriptMenu();
    ScriptMenu(const ScriptMenu&) = delete;
    ScriptMenu& operator=(const ScriptMenu&) = delete;

    SDL_JoystickID deviceInUse() const { return m_input.deviceInUse(); }
    bool isOpen() const { return !m_ui.scripts().openMenus().empty(); }
    // Before each picture. After a longer break, such as loading, the page goes on where it was: nobody has seen it meanwhile.
    void setTime(Uint64 now_ns);
    // Lets the script go on if the menu has been there for as long as it lasts. While it isn't seen its time begins anew.
    void endIfOver(bool is_seen);
    void handleEvent(const SDL_Event& event);
    // `draw_behind` draws what is seen behind the menu; it isn't called for one that covers all of the window.
    void draw(MenuPainter& painter, const std::function<void()>& draw_behind = {});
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
    std::optional<SDL_FRect> hintRect(bool is_back);  // of a GAME menu: what goes back, or confirms
    std::string openId() { return look().id; }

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
    bool typeLetters(const Shown& shown, const SDL_Event& event);
    void paste(const UiRow& row);
    void setText(const UiRow& row, std::string text);
    void goBack(const std::string& id);
    bool isWaiting(const UiMenu& menu) const;
    void useEvent(const Shown& shown, const SDL_Event& event);
    void handleMouse(const Shown& shown, const SDL_Event& event);
    bool pointAtClose(const Shown& shown, SDL_FPoint mouse);
    bool pointAtHints(const Shown& shown, SDL_FPoint mouse);
    void confirm(const Shown& shown);
    std::string shownText(const Shown& shown) const;
    void drawGame(MenuPainter& painter, const Shown& shown);
    bool goOnFromMouse(const Shown& shown, const MenuPress& press, const SDL_Event& event);

    GameUi& m_ui;
    MenuPlace& m_place;
    std::map<std::string, std::vector<MenuRow>> m_fallback;
    const MenuArt* m_art;
    MenuList m_list;
    MenuInput m_input;
    int m_number = 0;     // UiScripts::OpenMenu::number of the one that was shown last
    int m_ended = 0;      // and of the last one whose time was over: that is told only once
    Uint64 m_now_ns = 0, m_opened_ns = 0;
    std::string m_message;
    bool m_points_at_close = false;
    bool m_points_at_back = false, m_points_at_confirm = false;  // the hints of a GAME menu
};
