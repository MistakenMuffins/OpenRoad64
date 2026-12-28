// The debug panel: at the left side of a race that goes on, with everything that can be changed while it does. The mouse
// clicks, slides and scrolls it at any time. Keys and gamepads ride the bike, until the player gives them to the panel; then
// the race stands still, where it can.
#pragma once

#include <SDL3/SDL.h>

#include <string>
#include <vector>

#include "debug_rows.hpp"
#include "menu/menu_input.hpp"
#include "menu/menu_painter.hpp"
#include "menu/settings_menu.hpp"

enum DebugTab : int { DEBUG_SKY, DEBUG_ROAD, DEBUG_RIDERS, DEBUG_RACE, DEBUG_GRAPHICS, DEBUG_SOUND, DEBUG_BUGS, DEBUG_GAME, DEBUG_TAB_COUNT };

class DebugPanel {
public:
    // All but the last two have to stay. `next`: the choices for the next race, which the settings need.
    DebugPanel(MenuPlace& place, RaceDriver& driver, Settings& settings, const std::string& settings_path, RaceChoices& next, const RaceChoices& now, int player);

    MenuPlace& place() { return m_place; }
    int player() const { return m_player; }
    bool hasKeys() const { return m_has_keys; }
    void giveKeys(bool has_keys);
    bool wantsClose() const { return m_wants_close; }

    // Whether it was for the panel. Events of other windows' mice are not for here.
    bool handleEvent(const SDL_Event& event);
    void draw(MenuPainter& painter, int frame_rate);

    // For the test. Rectangles are in layout units.
    int tab() const { return m_tab; }
    std::vector<MenuRow> rows();
    static SDL_FRect tabRect(int tab);
    static SDL_FRect keysRect();
    static SDL_FRect closeRect();
    SDL_FRect rowRect(int row) const;
    static SDL_FRect barRect(const SDL_FRect& row);
    // The buttons of all its choices if they fit, or else the two arrows.
    static bool showsAll(const MenuRow& row, const SDL_FRect& rect);
    static std::vector<SDL_FRect> choiceRectsOf(const MenuRow& row, const SDL_FRect& rect);
    void scrollTo(int row);

private:
    enum class Pointed { NOTHING, TAB, KEYS, CLOSE, ROW };
    enum class Dragged { NOTHING, SLIDER, SCROLL_BAR };

    void openTab(int tab);
    void change(const MenuRow& row, int direction);
    void slide(const MenuRow& row, float across);
    void point(SDL_FPoint mouse);
    void click(SDL_FPoint mouse);
    void clickRow(SDL_FPoint mouse);
    void drag(SDL_FPoint mouse);
    void act(MenuAction action);
    void moveRow(int direction);
    void scroll(int rows);
    int scrollEnd();
    bool isShown(int row) const { return row >= m_scroll && row < m_scroll + rowsShown(); }
    static int rowsShown();
    static SDL_FRect scrollBarRect();
    void drawRow(MenuPainter& painter, const MenuRow& row, int index);
    void drawChoices(MenuPainter& painter, const MenuRow& row, const SDL_FRect& rect, int pointed);

    MenuPlace& m_place;
    RaceDriver& m_driver;
    DebugRows m_rows;
    SettingsMenu m_settings_menu;  // never open: only for its rows
    MenuInput m_input;
    const int m_player;
    int m_tab = DEBUG_SKY;
    int m_row = -1;    // the one in use, or -1
    int m_scroll = 0;  // so many rows are above the ones that are shown
    Pointed m_pointed = Pointed::NOTHING;
    int m_pointed_tab = 0;
    int m_pointed_choice = -1;  // in the row in use
    Dragged m_dragged = Dragged::NOTHING;
    bool m_has_keys = false;
    bool m_wants_close = false;
};
