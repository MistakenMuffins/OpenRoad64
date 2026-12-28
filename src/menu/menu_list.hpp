// A page's rows, one of them selected: the same with mouse, keyboard and gamepad. For the small menus; the
// settings have their own, with tabs and more kinds of rows.
#pragma once

#include <algorithm>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "menu_input.hpp"
#include "menu_painter.hpp"

enum class RowKind {
    HEADING,   // can't be selected, nor can the next two
    INFO,
    SPACE,
    CHOICE,    // on and off, or one of several
    VOLUME,    // `level` bars of VOLUME_MAX, set with the mouse by `set_level`
    SLIDER,    // `part` of the way, set with the mouse by `slide`
    CONTROL,   // an N64 input: its key is the value, its gamepad button is at the `right`
    ACTION,
    TEXT,      // to type; the page itself reads the keys. `change` pastes
    UNUSABLE,  // shown, but can't be changed; the help says why
};

struct MenuRow {
    RowKind kind;
    std::string label;
    std::string value;
    std::string help;
    std::function<void(int direction)> change;  // direction: so many choices on, or back if less than 0
    std::string note = {};                      // at the right end, small
    std::string key = {};                       // its name, the same in every language; only scripts' rows have one
    std::string right = {};                     // at the right end, as large as the rest
    std::optional<SDL_FColor> color = {};
    float part = 0;                             // of a SLIDER, 0 to 1
    std::function<void(float part)> slide = {};
    std::vector<std::string> choices = {};      // all of a CHOICE, if one can choose among them directly
    int chosen = 0;                             // of them
    int level = 0;                              // of a VOLUME
    std::function<void(int level)> set_level = {};
    std::function<void(const std::string& text)> set_text = {};  // of a TEXT in the settings, with each letter
    int most_letters = 24;                      // of a TEXT in the settings
    bool repeats = false;                       // a CHOICE that goes on while the key is held
    int input = 0;                              // of a CONTROL: its N64Input
    bool has_left = true, has_right = true;     // whether a CHOICE goes on to that side
    std::function<void()> use = {};                    // of a CHOICE: what confirming does, instead of the next choice
    std::function<void(int direction)> up_down = {};   // of a CHOICE: instead of going to another row
};

inline bool canBeSelected(const MenuRow& row) { return row.kind != RowKind::HEADING && row.kind != RowKind::INFO && row.kind != RowKind::SPACE; }

// A value's arrows are this wide, and so is the place for a click on the left one.
constexpr float MENU_ARROW_WIDTH = 50;
constexpr float MENU_SCROLL_BAR_WIDTH = 14;

// The bar of a SLIDER, within the row's value.
SDL_FRect sliderRect(const SDL_FRect& value);
// The end of a text that is being typed, as much of it as fits.
std::string endThatFits(const std::string& text, float width, const std::function<float(const std::string&)>& widthOf);

// One row with its value, arrows and note, as all menus show them. `value` is the part of `rect` with the value.
void drawMenuRow(MenuPainter& painter, const MenuRow& row, const SDL_FRect& rect, const SDL_FRect& value, bool is_selected, TextStyle style);

// Where a row is if they aren't all alike: from the end of the one before it, and from the list's left end.
struct RowPlace {
    float gap = 0, height = 0;
    float left = 0, value_left = 0;
    float text_size = 0;  // only for whoever draws it
    // Where it stands instead, in a menu whose rows aren't all below each other. The ones around it leave no room for it then.
    std::optional<SDL_FRect> rect = {};
    bool is_button = false;  // its brackets are at both ends of `rect`
    float bracket_width = 0;  // of a button; one half of it is beside `rect`
};

struct ListPlace {
    float left = 0, top = 0;
    float width = 0;
    float row_height = 0;
    float value_left = 0;  // from `left`
    float height = 1e9f;   // of all of it; more rows than fit in there scroll
    TextStyle style = {27.0f, 4.4f};
    std::vector<RowPlace> rows = {};  // empty: all are alike
};

class MenuList {
public:
    void place(ListPlace place) { m_place = std::move(place); }
    const ListPlace& placing() const { return m_place; }
    void select(int row) { m_selected = row; }
    int selected() const { return m_selected; }
    // Only one thing is highlighted at a time: not the selected row while the mouse is on something beside the rows. It is
    // again once the mouse is on a row, or with light().
    void light() { m_is_lit = true; }
    void dim() { m_is_lit = false; }
    bool isLit() const { return m_is_lit && m_held != Held::SCROLL_BAR; }

    // The rows are made anew each time, as every change may change others. These return whether the list used it.
    bool act(const std::vector<MenuRow>& rows, const MenuPress& press);
    bool pointAt(const std::vector<MenuRow>& rows, SDL_FPoint mouse);
    bool click(const std::vector<MenuRow>& rows, SDL_FPoint mouse);
    void leave() { m_bracket = 0; }  // the mouse goes elsewhere
    // Which bracket of the selected CHOICE a click would use: -1 the left one, 1 the right one, 0 none.
    int pointedBracket() const { return isLit() ? m_bracket : 0; }
    // While the button is held after a click: a slider or the scroll bar goes along.
    bool drag(const std::vector<MenuRow>& rows, SDL_FPoint mouse);
    void letGo() { m_held = Held::NOTHING; }

    void draw(MenuPainter& painter, const std::vector<MenuRow>& rows) const;
    void drawScrollBar(MenuPainter& painter, const std::vector<MenuRow>& rows, const SDL_FColor& color) const;  // if there is one

    // So many rows down; less than 0: up. False if they all fit.
    bool scroll(const std::vector<MenuRow>& rows, int count);
    void scrollToSelected(const std::vector<MenuRow>& rows);
    void scrollToTop() { m_scroll = 0; }

    // As far as they are scrolled now; those out of sight are above or below the list's place.
    SDL_FRect rowRect(int row) const;
    SDL_FRect listRect(const std::vector<MenuRow>& rows) const;  // all that is shown of it
    bool isShown(int row) const;
    SDL_FRect scrollBarRect() const;
    SDL_FRect valueRect(int row) const;
    SDL_FRect noteRect(int row) const;  // of a TEXT row: its button to paste

private:
    enum class Held { NOTHING, SLIDER, SCROLL_BAR };
    void move(const std::vector<MenuRow>& rows, int direction);
    bool hasPlacedRows() const { return std::ranges::any_of(m_place.rows, [](const RowPlace& row) { return row.rect.has_value(); }); }
    const RowPlace* placeOf(int row) const { return row >= 0 && static_cast<std::size_t>(row) < m_place.rows.size() ? &m_place.rows[static_cast<std::size_t>(row)] : nullptr; }
    void moveTowards(const std::vector<MenuRow>& rows, int right, int down);
    int bracketAt(const MenuRow& row, SDL_FPoint mouse) const;  // of the selected row, as pointedBracket()
    float heightOf(int row) const;  // with the gap above it
    int shownRows() const;          // how many fit from the first one that is shown
    int scrollEnd(const std::vector<MenuRow>& rows) const;
    void scrollWithMouse(const std::vector<MenuRow>& rows, SDL_FPoint mouse);

    ListPlace m_place;
    int m_selected = 0;
    int m_scroll = 0;  // so many rows are above the ones that are shown
    int m_bracket = 0;  // that the mouse is on
    Held m_held = Held::NOTHING;
    bool m_is_lit = true;
};

int findRow(const std::vector<MenuRow>& rows, const std::string& label);  // -1 if there is none
