#include "menu_input.hpp"

#include <cstdlib>

namespace {

constexpr int STICK_RELEASED = 10000;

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
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_MOTION:
    case SDL_EVENT_MOUSE_WHEEL:
        m_device = KEYS_AND_MOUSE;
        break;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        m_device = event.gbutton.which;
        break;
    case SDL_EVENT_GAMEPAD_AXIS_MOTION:
        if (std::abs(static_cast<int>(event.gaxis.value)) > STICK_PUSHED) {
            m_device = event.gaxis.which;
        }
        break;
    default:
        break;
    }
}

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
        SDL_ShowCursor();
        return press;
    default:
        return press;
    }
    if (press.action != MenuAction::NONE) {
        SDL_HideCursor();
    }
    return press;
}
