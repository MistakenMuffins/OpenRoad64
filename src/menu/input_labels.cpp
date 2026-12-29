#include "input_labels.hpp"

#include <string_view>

#include "core/lang.hpp"
#include "vector_font.hpp"

namespace {

// In N64Input's order.
constexpr const char* INPUT_KEYS[] = {
    "n64.stick_up", "n64.stick_down", "n64.stick_left", "n64.stick_right", "n64.a", "n64.b",
    "n64.z", "n64.start", "n64.l", "n64.r", "n64.c_up", "n64.c_down",
    "n64.c_left", "n64.c_right", "n64.dpad_up", "n64.dpad_down", "n64.dpad_left", "n64.dpad_right",
    "controls.lights",
};
static_assert(SDL_arraysize(INPUT_KEYS) == N64_INPUT_COUNT);

// The keys with a word on them. Letters, digits, signs and F1 are the same in every language, and
// rare keys such as those for music keep SDL's English names.
struct KeyName {
    SDL_Keycode key;
    const char* text_key;
};
constexpr KeyName KEY_NAMES[] = {
    {SDLK_RETURN, "keys.return"},
    {SDLK_ESCAPE, "keys.escape"},
    {SDLK_BACKSPACE, "keys.backspace"},
    {SDLK_TAB, "keys.tab"},
    {SDLK_SPACE, "keys.space"},
    {SDLK_CAPSLOCK, "keys.caps_lock"},
    {SDLK_PRINTSCREEN, "keys.print_screen"},
    {SDLK_SCROLLLOCK, "keys.scroll_lock"},
    {SDLK_PAUSE, "keys.pause"},
    {SDLK_INSERT, "keys.insert"},
    {SDLK_HOME, "keys.home"},
    {SDLK_PAGEUP, "keys.page_up"},
    {SDLK_DELETE, "keys.delete"},
    {SDLK_END, "keys.end"},
    {SDLK_PAGEDOWN, "keys.page_down"},
    {SDLK_RIGHT, "keys.right"},
    {SDLK_LEFT, "keys.left"},
    {SDLK_DOWN, "keys.down"},
    {SDLK_UP, "keys.up"},
    {SDLK_NUMLOCKCLEAR, "keys.num_lock"},
    {SDLK_APPLICATION, "keys.menu"},
    {SDLK_LCTRL, "keys.left_ctrl"},
    {SDLK_LSHIFT, "keys.left_shift"},
    {SDLK_LALT, "keys.left_alt"},
    {SDLK_LGUI, "keys.left_windows"},
    {SDLK_RCTRL, "keys.right_ctrl"},
    {SDLK_RSHIFT, "keys.right_shift"},
    {SDLK_RALT, "keys.right_alt"},
    {SDLK_RGUI, "keys.right_windows"},
    {SDLK_KP_ENTER, "keys.keypad_enter"},
};

std::string keyName(SDL_Keycode key) {
    for (const KeyName& name : KEY_NAMES) {
        if (name.key == key) {
            return langText(name.text_key);
        }
    }
    const std::string name = SDL_GetKeyName(key);
    constexpr std::string_view KEYPAD = "Keypad ";
    return name.starts_with(KEYPAD) ? langText("keys.keypad", {{"key", name.substr(KEYPAD.size())}}) : name;
}

// Of the connected gamepad, or an Xbox one if there is none.
SDL_GamepadType gamepadType() {
    SDL_GamepadType type = SDL_GAMEPAD_TYPE_XBOXONE;
    int count = 0;
    SDL_JoystickID* const gamepads = SDL_GetGamepads(&count);
    if (gamepads != nullptr && count > 0) {
        type = SDL_GetGamepadTypeForID(gamepads[0]);
    }
    SDL_free(gamepads);
    return type;
}

// What is printed on it.
std::string faceButtonLabel(SDL_GamepadButton button) {
    switch (SDL_GetGamepadButtonLabelForType(gamepadType(), button)) {
    case SDL_GAMEPAD_BUTTON_LABEL_A: return "A";
    case SDL_GAMEPAD_BUTTON_LABEL_B: return "B";
    case SDL_GAMEPAD_BUTTON_LABEL_X: return "X";
    case SDL_GAMEPAD_BUTTON_LABEL_Y: return "Y";
    case SDL_GAMEPAD_BUTTON_LABEL_CROSS: return langText("gamepad.cross");
    case SDL_GAMEPAD_BUTTON_LABEL_CIRCLE: return langText("gamepad.circle");
    case SDL_GAMEPAD_BUTTON_LABEL_SQUARE: return langText("gamepad.square");
    case SDL_GAMEPAD_BUTTON_LABEL_TRIANGLE: return langText("gamepad.triangle");
    default: break;
    }
    switch (button) {
    case SDL_GAMEPAD_BUTTON_SOUTH: return "A";
    case SDL_GAMEPAD_BUTTON_EAST: return "B";
    case SDL_GAMEPAD_BUTTON_WEST: return "X";
    default: return "Y";
    }
}

}  // namespace

std::string inputLabel(int input) {
    return langText(INPUT_KEYS[input]);
}

// What the player's own keyboard has there, if our lettering can draw it.
std::string keyLabel(SDL_Scancode key) {
    if (key == SDL_SCANCODE_UNKNOWN) {
        return langText("keys.none");
    }
    const SDL_Keycode code = SDL_GetKeyFromScancode(key, SDL_KMOD_NONE, false);
    const std::string name = SDL_GetKeyName(code);
    return !name.empty() && canDrawText(name) ? keyName(code) : SDL_GetScancodeName(key);
}

std::string padLabel(PadInput pad) {
    if (!pad.exists()) {
        return langText("keys.none");
    }
    const bool negative = pad.direction < 0;
    switch (pad.axis) {
    case SDL_GAMEPAD_AXIS_LEFTX: return langText(negative ? "gamepad.left_stick_left" : "gamepad.left_stick_right");
    case SDL_GAMEPAD_AXIS_LEFTY: return langText(negative ? "gamepad.left_stick_up" : "gamepad.left_stick_down");
    case SDL_GAMEPAD_AXIS_RIGHTX: return langText(negative ? "gamepad.right_stick_left" : "gamepad.right_stick_right");
    case SDL_GAMEPAD_AXIS_RIGHTY: return langText(negative ? "gamepad.right_stick_up" : "gamepad.right_stick_down");
    case SDL_GAMEPAD_AXIS_LEFT_TRIGGER: return langText("gamepad.left_trigger");
    case SDL_GAMEPAD_AXIS_RIGHT_TRIGGER: return langText("gamepad.right_trigger");
    default: break;
    }
    switch (pad.button) {
    case SDL_GAMEPAD_BUTTON_SOUTH:
    case SDL_GAMEPAD_BUTTON_EAST:
    case SDL_GAMEPAD_BUTTON_WEST:
    case SDL_GAMEPAD_BUTTON_NORTH: return faceButtonLabel(pad.button);
    case SDL_GAMEPAD_BUTTON_BACK: return langText("gamepad.back");
    case SDL_GAMEPAD_BUTTON_GUIDE: return langText("gamepad.guide");
    case SDL_GAMEPAD_BUTTON_START: return langText("gamepad.start");
    case SDL_GAMEPAD_BUTTON_LEFT_STICK: return langText("gamepad.left_stick_press");
    case SDL_GAMEPAD_BUTTON_RIGHT_STICK: return langText("gamepad.right_stick_press");
    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: return langText("gamepad.left_shoulder");
    case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: return langText("gamepad.right_shoulder");
    case SDL_GAMEPAD_BUTTON_DPAD_UP: return langText("gamepad.dpad_up");
    case SDL_GAMEPAD_BUTTON_DPAD_DOWN: return langText("gamepad.dpad_down");
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT: return langText("gamepad.dpad_left");
    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: return langText("gamepad.dpad_right");
    default: return SDL_GetGamepadStringForButton(pad.button);
    }
}

std::string shoulderLabel(bool right) {
    switch (gamepadType()) {
    case SDL_GAMEPAD_TYPE_PS3:
    case SDL_GAMEPAD_TYPE_PS4:
    case SDL_GAMEPAD_TYPE_PS5: return right ? "R1" : "L1";
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR: return right ? "R" : "L";
    default: return right ? "RB" : "LB";
    }
}
