// The first page of the Controls: a box for each player at this PC, which opens what he rides with, and a button that adds
// another one. It shows and finds them; the settings menu does what is chosen.
#pragma once
#include <SDL3/SDL.h>

#include "menu_painter.hpp"
#include "settings/controls.hpp"
#include "settings/race_choices.hpp"

class PlayerBoxes {
public:
    enum class Part { NOTHING, BOX, CROSS, ADD };  // the cross removes the box's player
    struct Spot {
        Part part = Part::NOTHING;
        int player = 0;  // of BOX and CROSS
        bool operator==(const Spot&) const = default;
    };

    PlayerBoxes(const RaceChoices& choices, const Controls& controls) : m_choices(choices), m_controls(controls) {}

    void place(const SDL_FRect& area, const SDL_FRect& add_button);
    Spot spotAt(SDL_FPoint mouse) const;

    Spot selected() const { return m_selected; }  // BOX or ADD
    void select(Spot spot) { m_selected = spot; }
    // To the box that way, or the button above them. False if there is nothing further up.
    bool move(int across, int down);

    // The selected one is highlighted only while it `is_in_use`. `pointed_cross`: under the mouse, or -1.
    void draw(MenuPainter& painter, bool is_in_use, int pointed_cross) const;

    bool canAdd() const { return m_choices.player_count < MAX_SCREEN_PLAYERS; }
    SDL_FRect boxRect(int player) const;
    SDL_FRect crossRect(int player) const;  // not of the first player's
    SDL_FRect addRect() const { return m_add_button; }

private:
    const RaceChoices& m_choices;
    const Controls& m_controls;
    SDL_FRect m_area = {};
    SDL_FRect m_add_button = {};
    Spot m_selected = {Part::BOX, 0};
};
