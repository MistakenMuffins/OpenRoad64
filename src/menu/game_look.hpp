// How a page of the main game looks (Look.GAME): the picture behind it, a heading in the picture's box, rows whose choices are
// between [ and ], or that stand where the script wants them, and what the buttons do in the box at the bottom. ScriptMenu shows it and has the input.
#pragma once
#include <SDL3/SDL.h>

#include <optional>
#include <string>
#include <vector>

#include "menu_art.hpp"
#include "menu_list.hpp"
#include "menu_painter.hpp"
#include "mods/ui_scripts.hpp"

class GameLook {
public:
    // Without `art`, as during a race, it has neither pictures nor letters of its own. `width` is the window's, in layout units.
    GameLook(const UiMenu& menu, const DrawKnowledge& knowledge, const MenuArt* art, float width);

    // Where the rows go. `script_rows` may have fewer of them, if the script has failed.
    ListPlace place(const std::vector<MenuRow>& rows, const std::vector<UiRow>& script_rows) const;
    std::optional<SDL_FRect> backHint() const { return m_back; }
    std::optional<SDL_FRect> confirmHint() const { return m_confirm; }

    struct State {
        double seconds = 0;       // since the page opened
        double pulse = 0;         // seconds of a clock that never starts again
        std::string text;         // the help, or what there is to say
        bool is_message = false;
        bool points_at_back = false, points_at_confirm = false;
    };
    void drawBackdrop(MenuPainter& painter) const;
    void draw(MenuPainter& painter, const MenuList& list, const std::vector<MenuRow>& rows, const std::vector<UiRow>& script_rows, const State& state) const;

private:
    float wide(const std::string& text, float size) const;  // of a text, in units
    float layoutX(float x) const { return m_left + x * UNIT; }
    SDL_FRect layoutRect(const DrawRect& rect) const { return {layoutX(rect.x), rect.y * UNIT, rect.width * UNIT, rect.height * UNIT}; }
    void placeHints();
    RowPlace placeAlone(const MenuRow& row, const UiRow& script_row, float size) const;
    void write(MenuPainter& painter, const std::string& text, float x, float y, float size, const DrawColor& color, bool has_shadow = true) const;
    // `bracket`: the one that the mouse is on, as MenuList::pointedBracket().
    void drawRow(MenuPainter& painter, const MenuRow& row, const SDL_FRect& rect, const SDL_FRect& value, bool is_selected, int bracket, float size,
                 const State& state) const;
    void drawButton(MenuPainter& painter, const MenuRow& row, bool has_brackets, const SDL_FRect& rect, bool is_selected, int bracket, float size,
                    const State& state) const;
    void drawHelp(MenuPainter& painter, const State& state) const;
    void drawHints(MenuPainter& painter, const State& state) const;

    static constexpr float UNIT = 1080.0f / VIEW_HEIGHT;  // layout units for each of the original's
    const UiMenu& m_menu;
    const DrawKnowledge& m_knowledge;
    float m_width;
    float m_left;  // of the original's screen
    BackdropPlaces m_places;
    std::optional<SDL_FRect> m_back, m_confirm;
};

// How far the rows of a page that has just opened still are to the left, from 1 to 0.
float slideLeft(double seconds);
