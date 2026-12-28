#pragma once
#include <SDL3/SDL.h>

#include "settings/controls.hpp"

enum class MenuAction { NONE, UP, DOWN, LEFT, RIGHT, CONFIRM, BACK, PREVIOUS_TAB, NEXT_TAB };

struct MenuPress {
    MenuAction action = MenuAction::NONE;
    bool repeat = false;  // a key being held down
};

// Turns keys, gamepad and right click into the same few actions. The cursor hides
// when keys or a gamepad take over, and returns with the mouse.
class MenuInput {
public:
    MenuInput() { ignorePushedSticks(); }

    MenuPress read(const SDL_Event& event);

    // What the menu was used with last: a gamepad or KEYS_AND_MOUSE. read() notices that, too.
    SDL_JoystickID deviceInUse() const { return m_device; }
    void useDevice(SDL_JoystickID device) { m_device = device; }
    void noticeDevice(const SDL_Event& event);

    // Whether this is only a mouse that trembles where it lies, while keys or a gamepad are used: a push against the desk must not
    // take the highlight away. Ask after read(). A real move of the hand, a click or the wheel wakes the mouse.
    static bool isTremble(const SDL_Event& event);

    // Ignores this push of the left stick, until it comes back to the middle.
    void ignorePush(SDL_GamepadAxis axis);
    // The same for each that is pushed now: whoever opens a menu while he steers doesn't change anything in it with that.
    void ignorePushedSticks();

private:
    MenuAction readStick(const SDL_GamepadAxisEvent& axis);

    bool m_stick_held[2] = {};  // across, up-down
    SDL_JoystickID m_device = KEYS_AND_MOUSE;
};

// How far a stick or trigger has to go to count.
constexpr int STICK_PUSHED = 20000;
