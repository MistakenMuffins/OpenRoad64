// What the panels of the World Editor and the Animation Maker are made of. An editor has one list of its controls, which is
// drawn, clicked, and gone through with the arrows or a gamepad.
#pragma once

#include <SDL3/SDL.h>

#include <string>
#include <vector>

#include "menu/menu_painter.hpp"

struct EditorControl {
    enum class Kind { BUTTON, CHOICE, SLIDER, ROW, TEXT };  // CHOICE: its left quarter goes back

    int id = 0;
    SDL_FRect rect = {};
    std::string label;
    Kind kind = Kind::BUTTON;
    bool is_on = false;
    float value = 0;  // of a slider, from 0 to 1
};

const EditorControl* controlAt(const std::vector<EditorControl>& controls, SDL_FPoint mouse);  // null: none
// Which way a click on it goes: -1 or 1.
int directionAt(const EditorControl& control, SDL_FPoint mouse);
// The nearest one that way, or `now` if there is none. One of `across` and `down` is 0.
const EditorControl& controlBeside(const std::vector<EditorControl>& controls, const EditorControl& now, int across, int down);

// `placeholder` is what an empty TEXT shows.
void drawControl(MenuPainter& painter, const EditorControl& control, bool is_focused, const std::string& placeholder);

// What the keys do now, at the lower end of `area` in as many rows as they need.
void drawKeyHints(MenuPainter& painter, const std::vector<Hint>& hints, const SDL_FRect& area);

// Thick lines and marks in one go.
class LineDrawer {
public:
    void line(SDL_FPoint a, SDL_FPoint b, float width, const DrawColor& color);
    void diamond(SDL_FPoint at, float size, const DrawColor& color);
    void quad(SDL_FPoint a, SDL_FPoint b, SDL_FPoint c, SDL_FPoint d, const DrawColor& color);
    void triangle(SDL_FPoint a, SDL_FPoint b, SDL_FPoint c, const DrawColor& color);
    void paint(MenuPainter& painter) const;

private:
    DrawnTriangles m_shapes;
};
