// On top of the Controls: a tab for each player at this PC, and a last one that adds another. It shows and finds them; the
// settings menu does what is chosen.
#pragma once
#include <SDL3/SDL.h>

#include "menu_painter.hpp"
#include "settings/controls.hpp"
#include "settings/race_choices.hpp"

class PlayerTabs {
public:
    enum class Part { NOTHING, TAB, CROSS, ADD };  // the cross removes the tab's player
    struct Spot {
        Part part = Part::NOTHING;
        int player = 0;  // of TAB and CROSS
        bool operator==(const Spot&) const = default;
    };

    PlayerTabs(const RaceChoices& choices, const Controls& controls) : m_choices(choices), m_controls(controls) {}

    void place(const SDL_FRect& area) { m_area = area; }
    Spot spotAt(SDL_FPoint mouse) const;

    // The `open` player's rows are shown below. `lit` is what is selected or under the mouse, if any of it is.
    void draw(MenuPainter& painter, int open, Spot lit) const;

    bool canAdd() const { return m_choices.player_count < MAX_SCREEN_PLAYERS; }
    SDL_FRect tabRect(int player) const;
    SDL_FRect crossRect(int player) const;  // not of the first player's
    SDL_FRect addRect() const { return tabRect(m_choices.player_count); }  // only if there is room for one

private:
    const RaceChoices& m_choices;
    const Controls& m_controls;
    SDL_FRect m_area = {};
};
