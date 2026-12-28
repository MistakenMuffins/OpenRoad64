#include "menu_input.hpp"

#include <cmath>
#include <cstdlib>

namespace {

constexpr int STICK_RELEASED = 10000;

// There is one mouse for all menus. It rests from the moment that a key or gamepad is used.
struct RestingMouse {
    bool rests = false;
    SDL_FPoint at = {};
    Uint64 moved_ns = 0;  // the last time
};
RestingMouse g_mouse;

void restMouse() {
    g_mouse.rests = true;
    SDL_GetMouseState(&g_mouse.at.x, &g_mouse.at.y);
}

// A hand moves it this far in one go; many small pushes with time between them don't add up.
void moveMouse(const SDL_MouseMotionEvent& motion) {
    constexpr float FAR_ENOUGH = 12;  // pixels
    constexpr Uint64 PAUSE_NS = 300 * SDL_NS_PER_MS;
    if (motion.timestamp > g_mouse.moved_ns + PAUSE_NS) {
        g_mouse.at = {motion.x - motion.xrel, motion.y - motion.yrel};
    }
    g_mouse.moved_ns = motion.timestamp;
    if (std::hypot(motion.x - g_mouse.at.x, motion.y - g_mouse.at.y) > FAR_ENOUGH) {
        g_mouse.rests = false;
    }
}

MenuAction keyAction(const SDL_KeyboardEvent& key) {
    switch (key.key) {
    case SDLK_UP:
    case SDLK_W:
        return MenuAction::UP;
    case SDLK_DOWN:
    case SDLK_S:
        return MenuAction::DOWN;
    case SDLK_LEFT:
    case SDLK_A:
        return MenuAction::LEFT;
    case SDLK_RIGHT:
    case SDLK_D:
        return MenuAction::RIGHT;
    case SDLK_RETURN:
    case SDLK_SPACE:
        return (key.mod & SDL_KMOD_ALT) == 0 ? MenuAction::CONFIRM : MenuAction::NONE;
    case SDLK_ESCAPE:
        return MenuAction::BACK;
    case SDLK_Q:
    case SDLK_PAGEUP:
        return MenuAction::PREVIOUS_TAB;
    case SDLK_E:
    case SDLK_PAGEDOWN:
        return MenuAction::NEXT_TAB;
    case SDLK_TAB:
        if ((key.mod & SDL_KMOD_ALT) != 0) {
            return MenuAction::NONE;
        }
        return (key.mod & SDL_KMOD_SHIFT) != 0 ? MenuAction::PREVIOUS_TAB : MenuAction::NEXT_TAB;
    default:
        return MenuAction::NONE;
    }
}

MenuAction buttonAction(Uint8 button) {
    switch (button) {
    case SDL_GAMEPAD_BUTTON_DPAD_UP:
        return MenuAction::UP;
    case SDL_GAMEPAD_BUTTON_DPAD_DOWN:
        return MenuAction::DOWN;
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT:
        return MenuAction::LEFT;
    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT:
        return MenuAction::RIGHT;
    case SDL_GAMEPAD_BUTTON_SOUTH:
    case SDL_GAMEPAD_BUTTON_START:
        return MenuAction::CONFIRM;
    case SDL_GAMEPAD_BUTTON_EAST:
        return MenuAction::BACK;
    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER:
        return MenuAction::PREVIOUS_TAB;
    case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER:
        return MenuAction::NEXT_TAB;
    default:
        return MenuAction::NONE;
    }
}

}  // namespace

// One push of the stick is one step; it has to come back before the next.
MenuAction MenuInput::readStick(const SDL_GamepadAxisEvent& axis) {
    if (axis.axis != SDL_GAMEPAD_AXIS_LEFTX && axis.axis != SDL_GAMEPAD_AXIS_LEFTY) {
        return MenuAction::NONE;
    }
    bool& held = m_stick_held[axis.axis];
    const int push = std::abs(static_cast<int>(axis.value));
    if (push < STICK_RELEASED) {
        held = false;
    }
    if (held || push <= STICK_PUSHED) {
        return MenuAction::NONE;
    }
    held = true;
    if (axis.axis == SDL_GAMEPAD_AXIS_LEFTX) {
        return axis.value < 0 ? MenuAction::LEFT : MenuAction::RIGHT;
    }
    return axis.value < 0 ? MenuAction::UP : MenuAction::DOWN;
}

void MenuInput::ignorePush(SDL_GamepadAxis axis) {
    if (axis == SDL_GAMEPAD_AXIS_LEFTX || axis == SDL_GAMEPAD_AXIS_LEFTY) {
        m_stick_held[axis] = true;
    }
}

void MenuInput::ignorePushedSticks() {
    int count = 0;
    SDL_JoystickID* const gamepads = SDL_GetGamepads(&count);
    for (int i = 0; i < count; i++) {
        SDL_Gamepad* const gamepad = SDL_GetGamepadFromID(gamepads[i]);  // null if nobody uses it
        for (const SDL_GamepadAxis axis : {SDL_GAMEPAD_AXIS_LEFTX, SDL_GAMEPAD_AXIS_LEFTY}) {
            if (gamepad != nullptr && std::abs(static_cast<int>(SDL_GetGamepadAxis(gamepad, axis))) >= STICK_RELEASED) {
                ignorePush(axis);
            }
        }
    }
    SDL_free(gamepads);
}

void MenuInput::noticeDevice(const SDL_Event& event) {
    switch (event.type) {
    case SDL_EVENT_KEY_DOWN:
        restMouse();
        m_device = KEYS_AND_MOUSE;
        break;
    case SDL_EVENT_MOUSE_MOTION:
        moveMouse(event.motion);
        if (!g_mouse.rests) {
            m_device = KEYS_AND_MOUSE;
        }
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_WHEEL:
        g_mouse.rests = false;
        m_device = KEYS_AND_MOUSE;
        break;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        restMouse();
        m_device = event.gbutton.which;
        break;
    case SDL_EVENT_GAMEPAD_AXIS_MOTION:
        if (std::abs(static_cast<int>(event.gaxis.value)) > STICK_PUSHED) {
            restMouse();
            m_device = event.gaxis.which;
        }
        break;
    default:
        break;
    }
}

bool MenuInput::isTremble(const SDL_Event& event) { return event.type == SDL_EVENT_MOUSE_MOTION && g_mouse.rests; }

MenuPress MenuInput::read(const SDL_Event& event) {
    noticeDevice(event);
    MenuPress press;
    switch (event.type) {
    case SDL_EVENT_KEY_DOWN:
        press = {keyAction(event.key), event.key.repeat};
        break;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        press.action = buttonAction(event.gbutton.button);
        break;
    case SDL_EVENT_GAMEPAD_AXIS_MOTION:
        press.action = readStick(event.gaxis);
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        SDL_ShowCursor();
        return {event.button.button == SDL_BUTTON_RIGHT ? MenuAction::BACK : MenuAction::NONE, false};
    case SDL_EVENT_MOUSE_MOTION:
        if (!isTremble(event)) {
            SDL_ShowCursor();
        }
        return press;
    default:
        return press;
    }
    if (press.action != MenuAction::NONE) {
        SDL_HideCursor();
    }
    return press;
}
