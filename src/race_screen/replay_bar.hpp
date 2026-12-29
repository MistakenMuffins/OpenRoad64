// What one watches a replay with: a bar at the bottom of the picture. The mouse clicks it, and all of it also has keys and gamepad
// buttons. It hides while nobody touches anything.
#pragma once

#include <SDL3/SDL.h>

#include <vector>

#include "menu/menu_input.hpp"
#include "menu/menu_painter.hpp"
#include "race_window.hpp"
#include "replay_race.hpp"

class ReplayBar {
public:
    enum class Button { BACK, PLAY, FORWARD, SLOWER, FASTER, PREVIOUS_RIDER, NEXT_RIDER, CAMERA, LEAVE };
    static constexpr int BUTTON_COUNT = 9;

    explicit ReplayBar(ReplayRace& race) : m_race(race) {}

    // Returns whether the player wants the next camera: that is the screen's.
    bool handleEvent(const SDL_Event& event, const RaceWindow& window, Uint64 now_ns);
    void draw(MenuPainter& painter, float width, Uint64 now_ns);
    bool isShown(Uint64 now_ns) const;

    // In layout units, also for the test.
    static SDL_FRect buttonRect(Button button, float width);
    static SDL_FRect timeRect(float width);

private:
    bool press(Button button);
    bool handleCrashEvent(const SDL_Event& event);
    bool handleMouse(const SDL_Event& event, const RaceWindow& window);
    std::optional<Button> buttonAt(SDL_FPoint mouse, float width) const;
    void slideTo(SDL_FPoint mouse, float width);
    void drawCrash(MenuPainter& painter, float width) const;
    std::vector<Hint> hints() const;

    ReplayRace& m_race;
    MenuInput m_input;  // only for which device is in use
    std::optional<Button> m_pointed;
    bool m_is_sliding = false;
    bool m_stick_is_held = false;
    Uint64 m_used_ns = 0;
};
