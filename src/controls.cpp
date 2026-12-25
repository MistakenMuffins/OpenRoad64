#include "controls.hpp"

#include <algorithm>
#include <utility>

#include "core/lang.hpp"
#include "vector_font.hpp"

namespace {

constexpr PadInput padButton(SDL_GamepadButton button) {
    return {button, SDL_GAMEPAD_AXIS_INVALID, 0};
}

constexpr PadInput padAxis(SDL_GamepadAxis axis, int direction) {
    return {SDL_GAMEPAD_BUTTON_INVALID, axis, direction};
}

struct InputInfo {
    const char* file_name;
    const char* label_key;
    SDL_Scancode default_keys[KEY_SET_COUNT];
    PadInput default_pad;
};

// In N64Input's order.
constexpr InputInfo INPUTS[] = {
    {"stick_up", "n64.stick_up", {SDL_SCANCODE_R, SDL_SCANCODE_PAGEUP}, padAxis(SDL_GAMEPAD_AXIS_LEFTY, -1)},
    {"stick_down", "n64.stick_down", {SDL_SCANCODE_F, SDL_SCANCODE_PAGEDOWN}, padAxis(SDL_GAMEPAD_AXIS_LEFTY, 1)},
    {"stick_left", "n64.stick_left", {SDL_SCANCODE_A, SDL_SCANCODE_LEFT}, padAxis(SDL_GAMEPAD_AXIS_LEFTX, -1)},
    {"stick_right", "n64.stick_right", {SDL_SCANCODE_D, SDL_SCANCODE_RIGHT}, padAxis(SDL_GAMEPAD_AXIS_LEFTX, 1)},
    {"a", "n64.a", {SDL_SCANCODE_SPACE, SDL_SCANCODE_RCTRL}, padButton(SDL_GAMEPAD_BUTTON_SOUTH)},
    {"b", "n64.b", {SDL_SCANCODE_B, SDL_SCANCODE_RSHIFT}, padButton(SDL_GAMEPAD_BUTTON_EAST)},
    {"z", "n64.z", {SDL_SCANCODE_W, SDL_SCANCODE_UP}, padAxis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, 1)},
    {"start", "n64.start", {SDL_SCANCODE_P, SDL_SCANCODE_RETURN}, padButton(SDL_GAMEPAD_BUTTON_START)},
    {"l", "n64.l", {SDL_SCANCODE_Q, SDL_SCANCODE_I}, padButton(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER)},
    {"r", "n64.r", {SDL_SCANCODE_S, SDL_SCANCODE_DOWN}, padAxis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER, 1)},
    {"c_up", "n64.c_up", {SDL_SCANCODE_E, SDL_SCANCODE_O}, padAxis(SDL_GAMEPAD_AXIS_RIGHTY, -1)},
    {"c_down", "n64.c_down", {SDL_SCANCODE_C, SDL_SCANCODE_K}, padAxis(SDL_GAMEPAD_AXIS_RIGHTY, 1)},
    {"c_left", "n64.c_left", {SDL_SCANCODE_X, SDL_SCANCODE_J}, padAxis(SDL_GAMEPAD_AXIS_RIGHTX, -1)},
    {"c_right", "n64.c_right", {SDL_SCANCODE_V, SDL_SCANCODE_L}, padAxis(SDL_GAMEPAD_AXIS_RIGHTX, 1)},
    {"dpad_up", "n64.dpad_up", {SDL_SCANCODE_1, SDL_SCANCODE_KP_8}, padButton(SDL_GAMEPAD_BUTTON_DPAD_UP)},
    {"dpad_down", "n64.dpad_down", {SDL_SCANCODE_2, SDL_SCANCODE_KP_2}, padButton(SDL_GAMEPAD_BUTTON_DPAD_DOWN)},
    {"dpad_left", "n64.dpad_left", {SDL_SCANCODE_3, SDL_SCANCODE_KP_4}, padButton(SDL_GAMEPAD_BUTTON_DPAD_LEFT)},
    {"dpad_right", "n64.dpad_right", {SDL_SCANCODE_4, SDL_SCANCODE_KP_6}, padButton(SDL_GAMEPAD_BUTTON_DPAD_RIGHT)},
};
static_assert(SDL_arraysize(INPUTS) == N64_INPUT_COUNT);

std::string keySetName(int key_set) {
    return "key" + std::to_string(key_set + 1) + "_";
}

// "a", "leftshoulder"; a stick or trigger ends in its direction: "leftx-".
std::string padToText(PadInput pad) {
    if (pad.button != SDL_GAMEPAD_BUTTON_INVALID) {
        return SDL_GetGamepadStringForButton(pad.button);
    }
    return std::string(SDL_GetGamepadStringForAxis(pad.axis)) + (pad.direction < 0 ? "-" : "+");
}

bool padFromText(const std::string& text, PadInput& pad) {
    if (text.empty()) {
        return false;
    }
    if (text.back() == '-' || text.back() == '+') {
        const SDL_GamepadAxis axis = SDL_GetGamepadAxisFromString(text.substr(0, text.size() - 1).c_str());
        pad = padAxis(axis, text.back() == '-' ? -1 : 1);
        return axis != SDL_GAMEPAD_AXIS_INVALID;
    }
    pad = padButton(SDL_GetGamepadButtonFromString(text.c_str()));
    return pad.button != SDL_GAMEPAD_BUTTON_INVALID;
}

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

// What is printed on the connected gamepad, or on an Xbox one if there is none.
std::string faceButtonLabel(SDL_GamepadButton button) {
    SDL_GamepadType type = SDL_GAMEPAD_TYPE_XBOXONE;
    int count = 0;
    SDL_JoystickID* const gamepads = SDL_GetGamepads(&count);
    if (gamepads != nullptr && count > 0) {
        type = SDL_GetGamepadTypeForID(gamepads[0]);
    }
    SDL_free(gamepads);
    switch (SDL_GetGamepadButtonLabelForType(type, button)) {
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

Controls::Controls() {
    for (int input = 0; input < N64_INPUT_COUNT; input++) {
        for (int key_set = 0; key_set < KEY_SET_COUNT; key_set++) {
            keys[key_set][input] = INPUTS[input].default_keys[key_set];
        }
        pad[input] = INPUTS[input].default_pad;
    }
}

void bindKey(Controls& controls, int key_set, int input, SDL_Scancode key) {
    const SDL_Scancode before = controls.keys[key_set][input];
    for (KeySet& keys : controls.keys) {
        std::ranges::replace(keys, key, before);
    }
    controls.keys[key_set][input] = key;
}

void bindPad(Controls& controls, int input, PadInput pad) {
    std::ranges::replace(controls.pad, pad, PadInput(controls.pad[input]));
    controls.pad[input] = pad;
}

std::string writeControls(const Controls& controls) {
    std::string text;
    for (int input = 0; input < N64_INPUT_COUNT; input++) {
        const std::string name = INPUTS[input].file_name;
        for (int key_set = 0; key_set < KEY_SET_COUNT; key_set++) {
            text += keySetName(key_set) + name + "=" + SDL_GetScancodeName(controls.keys[key_set][input]) + "\n";
        }
        text += "pad_" + name + "=" + padToText(controls.pad[input]) + "\n";
    }
    return text;
}

void readControl(Controls& controls, const std::string& name, const std::string& value) {
    for (int input = 0; input < N64_INPUT_COUNT; input++) {
        const std::string file_name = INPUTS[input].file_name;
        for (int key_set = 0; key_set < KEY_SET_COUNT; key_set++) {
            const SDL_Scancode key = name == keySetName(key_set) + file_name ? SDL_GetScancodeFromName(value.c_str()) : SDL_SCANCODE_UNKNOWN;
            if (key != SDL_SCANCODE_UNKNOWN) {
                controls.keys[key_set][input] = key;
            }
        }
        if (name == "pad_" + file_name) {
            PadInput pad;
            if (padFromText(value, pad)) {
                controls.pad[input] = pad;
            }
        }
    }
}

std::string inputLabel(int input) {
    return langText(INPUTS[input].label_key);
}

// What the player's own keyboard has there, if our lettering can draw it.
std::string keyLabel(SDL_Scancode key) {
    const SDL_Keycode code = SDL_GetKeyFromScancode(key, SDL_KMOD_NONE, false);
    const std::string name = SDL_GetKeyName(code);
    return !name.empty() && canDrawText(name) ? keyName(code) : SDL_GetScancodeName(key);
}

std::string padLabel(PadInput pad) {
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
