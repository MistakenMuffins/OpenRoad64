#pragma once
#include <SDL3/SDL.h>

enum class MenuAction { NONE, UP, DOWN, LEFT, RIGHT, CONFIRM, BACK, PREVIOUS_TAB, NEXT_TAB };

struct MenuPress {
    MenuAction action = MenuAction::NONE;
    bool repeat = false;  // a key being held down
};

// Turns keys, gamepad and right click into the same few actions. The cursor hides
// when keys or a gamepad take over, and returns with the mouse.
class MenuInput {
public:
    MenuPress read(const SDL_Event& event);

    // Ignores this push of the left stick, until it comes back to the middle.
    void ignorePush(SDL_GamepadAxis axis);

private:
    MenuAction readStick(const SDL_GamepadAxisEvent& axis);

    bool m_stick_held[2] = {};  // across, up-down
};

// How far a stick or trigger has to go to count.
constexpr int STICK_PUSHED = 20000;
