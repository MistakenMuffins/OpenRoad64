// A page's rows, one of them selected: the same with mouse, keyboard and gamepad. For the small menus; the
// settings have their own, with tabs and more kinds of rows.
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "menu_input.hpp"
#include "menu_painter.hpp"

enum class RowKind {
    HEADING,   // can't be selected
    CHOICE,    // on and off, or one of several
    VOLUME,
    CONTROL,   // an N64 input with its keys and gamepad button
    ACTION,
    TEXT,      // to type; the page itself reads the keys. `change` pastes
    UNUSABLE,  // shown, but can't be changed; the help says why
};

struct MenuRow {
    RowKind kind;
    std::string label;
    std::string value;
    std::string help;
    std::function<void(int direction)> change;  // direction: -1 back, 1 on
    std::string note = {};                      // at the right end, small
};

// A value's arrows are this wide, and so is the place for a click on the left one.
constexpr float MENU_ARROW_WIDTH = 50;

// One row with its value, arrows and note, as all menus show them. `value` is the part of `rect` with the value.
void drawMenuRow(MenuPainter& painter, const MenuRow& row, const SDL_FRect& rect, const SDL_FRect& value, bool is_selected, TextStyle style);

struct ListPlace {
    float left = 0, top = 0;
    float width = 0;
    float row_height = 0;
    float value_left = 0;  // from `left`
    TextStyle style = {27.0f, 4.4f};
};

class MenuList {
public:
    void place(const ListPlace& place) { m_place = place; }
    void select(int row) { m_selected = row; }
    int selected() const { return m_selected; }

    // The rows are made anew each time, as every change may change others. These return whether the list used it.
    bool act(const std::vector<MenuRow>& rows, const MenuPress& press);
    bool pointAt(const std::vector<MenuRow>& rows, SDL_FPoint mouse);
    bool click(const std::vector<MenuRow>& rows, SDL_FPoint mouse);

    void draw(MenuPainter& painter, const std::vector<MenuRow>& rows) const;

    SDL_FRect rowRect(int row) const;
    SDL_FRect valueRect(int row) const;
    SDL_FRect noteRect(int row) const;  // of a TEXT row: its button to paste

private:
    void move(const std::vector<MenuRow>& rows, int direction);

    ListPlace m_place;
    int m_selected = 0;
};

int findRow(const std::vector<MenuRow>& rows, const std::string& label);  // -1 if there is none
