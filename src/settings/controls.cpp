#include "controls.hpp"

#include <algorithm>
#include <optional>
#include <utility>

namespace {

constexpr PadInput padButton(SDL_GamepadButton button) {
    return {button, SDL_GAMEPAD_AXIS_INVALID, 0};
}

constexpr PadInput padAxis(SDL_GamepadAxis axis, int direction) {
    return {SDL_GAMEPAD_BUTTON_INVALID, axis, direction};
}

struct InputInfo {
    const char* file_name;
    SDL_Scancode default_keys[2];  // of the first two players
    PadInput default_pad;
    std::optional<PadInput> camera_pad = {};  // while the right stick is for the camera, if that is another one
};

// In N64Input's order.
constexpr InputInfo INPUTS[] = {
    {"stick_up", {SDL_SCANCODE_R, SDL_SCANCODE_PAGEUP}, padAxis(SDL_GAMEPAD_AXIS_LEFTY, -1)},
    {"stick_down", {SDL_SCANCODE_F, SDL_SCANCODE_PAGEDOWN}, padAxis(SDL_GAMEPAD_AXIS_LEFTY, 1)},
    {"stick_left", {SDL_SCANCODE_A, SDL_SCANCODE_LEFT}, padAxis(SDL_GAMEPAD_AXIS_LEFTX, -1)},
    {"stick_right", {SDL_SCANCODE_D, SDL_SCANCODE_RIGHT}, padAxis(SDL_GAMEPAD_AXIS_LEFTX, 1)},
    {"a", {SDL_SCANCODE_SPACE, SDL_SCANCODE_RCTRL}, padButton(SDL_GAMEPAD_BUTTON_SOUTH)},
    {"b", {SDL_SCANCODE_B, SDL_SCANCODE_RSHIFT}, padButton(SDL_GAMEPAD_BUTTON_EAST), PadInput{}},
    {"z", {SDL_SCANCODE_W, SDL_SCANCODE_UP}, padAxis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, 1), padAxis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER, 1)},
    {"start", {SDL_SCANCODE_LALT, SDL_SCANCODE_RETURN}, padButton(SDL_GAMEPAD_BUTTON_START)},
    {"l", {SDL_SCANCODE_Q, SDL_SCANCODE_I}, padButton(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER)},
    {"r", {SDL_SCANCODE_S, SDL_SCANCODE_DOWN}, padAxis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER, 1), padAxis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, 1)},
    {"c_up", {SDL_SCANCODE_E, SDL_SCANCODE_O}, padAxis(SDL_GAMEPAD_AXIS_RIGHTY, -1), padButton(SDL_GAMEPAD_BUTTON_NORTH)},
    {"c_down", {SDL_SCANCODE_C, SDL_SCANCODE_K}, padAxis(SDL_GAMEPAD_AXIS_RIGHTY, 1), padButton(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER)},
    {"c_left", {SDL_SCANCODE_X, SDL_SCANCODE_J}, padAxis(SDL_GAMEPAD_AXIS_RIGHTX, -1), padButton(SDL_GAMEPAD_BUTTON_WEST)},
    {"c_right", {SDL_SCANCODE_V, SDL_SCANCODE_L}, padAxis(SDL_GAMEPAD_AXIS_RIGHTX, 1), padButton(SDL_GAMEPAD_BUTTON_EAST)},
    {"dpad_up", {SDL_SCANCODE_1, SDL_SCANCODE_KP_8}, padButton(SDL_GAMEPAD_BUTTON_DPAD_UP)},
    {"dpad_down", {SDL_SCANCODE_2, SDL_SCANCODE_KP_2}, padButton(SDL_GAMEPAD_BUTTON_DPAD_DOWN)},
    {"dpad_left", {SDL_SCANCODE_3, SDL_SCANCODE_KP_4}, padButton(SDL_GAMEPAD_BUTTON_DPAD_LEFT)},
    {"dpad_right", {SDL_SCANCODE_4, SDL_SCANCODE_KP_6}, padButton(SDL_GAMEPAD_BUTTON_DPAD_RIGHT)},
    {"lights", {SDL_SCANCODE_H, SDL_SCANCODE_U}, padButton(SDL_GAMEPAD_BUTTON_LEFT_STICK)},
};
static_assert(SDL_arraysize(INPUTS) == N64_INPUT_COUNT);

PlayerControls defaultControls(int player) {
    PlayerControls controls;
    for (int input = 0; input < N64_INPUT_COUNT; input++) {
        if (player < static_cast<int>(std::size(INPUTS[input].default_keys))) {
            controls.keys[input] = INPUTS[input].default_keys[player];
        }
        const InputInfo& info = INPUTS[input];
        controls.pad[input] = info.default_pad;
        controls.camera_pad[input] = info.camera_pad.value_or(info.default_pad);
    }
    controls.has_mouse_look = player == 0;  // it is one for all
    return controls;
}

bool hasKey(const PlayerControls& controls, SDL_Scancode key) { return std::ranges::find(controls.keys, key) != controls.keys.end(); }

// The first that has it, or -1.
template <class Set, class Input>
int inputWith(const Set& set, const Input& wanted) {
    const auto found = std::ranges::find(set, wanted);
    return found == set.end() ? -1 : static_cast<int>(found - set.begin());
}

// Another player who has it, or -1.
int whoElseHas(const Controls& controls, int player, SDL_Scancode key) {
    for (int other = 0; other < MAX_SCREEN_PLAYERS; other++) {
        if (other != player && hasKey(controls.players[other], key)) {
            return other;
        }
    }
    return -1;
}

// Changes nothing if there is no such thing.
void padFromText(const std::string& text, PadInput& pad) {
    if (text.empty()) {
        pad = {};
    } else if (text.ends_with('-') || text.ends_with('+')) {
        const SDL_GamepadAxis axis = SDL_GetGamepadAxisFromString(text.substr(0, text.size() - 1).c_str());
        if (axis != SDL_GAMEPAD_AXIS_INVALID) {
            pad = padAxis(axis, text.back() == '-' ? -1 : 1);
        }
    } else if (const SDL_GamepadButton button = SDL_GetGamepadButtonFromString(text.c_str()); button != SDL_GAMEPAD_BUTTON_INVALID) {
        pad = button != SETTINGS_BUTTON ? padButton(button) : PadInput{};
    }
}

}  // namespace

std::string padToText(PadInput pad) {
    if (!pad.exists()) {
        return "";
    }
    if (pad.button != SDL_GAMEPAD_BUTTON_INVALID) {
        return SDL_GetGamepadStringForButton(pad.button);
    }
    return std::string(SDL_GetGamepadStringForAxis(pad.axis)) + (pad.direction < 0 ? "-" : "+");
}

PadInput padFromText(const std::string& text) {
    PadInput pad;
    padFromText(text, pad);
    return pad;
}

bool isReserved(SDL_Scancode key) { return key == SETTINGS_KEY || key == DEBUG_KEY || key == LIGHTS_KEY; }

bool opensSettings(const SDL_Event& event) {
    return (event.type == SDL_EVENT_KEY_DOWN && event.key.scancode == SETTINGS_KEY && !event.key.repeat) ||
           (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && event.gbutton.button == SETTINGS_BUTTON);
}

bool opensDebug(const SDL_Event& event) { return event.type == SDL_EVENT_KEY_DOWN && event.key.scancode == DEBUG_KEY && !event.key.repeat; }

// Not with Alt, which closes the window.
bool switchesLights(const SDL_Event& event) {
    return event.type == SDL_EVENT_KEY_DOWN && event.key.scancode == LIGHTS_KEY && !event.key.repeat && (event.key.mod & SDL_KMOD_ALT) == 0;
}

Uint16 rumbleStrength(int rumble) {
    switch (rumble) {
    case RUMBLE_OFF: return 0;
    case RUMBLE_LIGHT: return 0x4000;
    case RUMBLE_MEDIUM: return 0x8000;
    default: return 0xC000;
    }
}

Controls::Controls() {
    for (int player = 0; player < MAX_SCREEN_PLAYERS; player++) {
        players[player] = defaultControls(player);
    }
}

bool hasKeys(const PlayerControls& controls) {
    return std::ranges::any_of(controls.keys, [](SDL_Scancode key) { return key != SDL_SCANCODE_UNKNOWN; });
}

KeyTrade bindKey(Controls& controls, int player, int input, SDL_Scancode key) {
    if (isReserved(key)) {
        return {.is_refused = true};
    }
    KeySet& own = controls.players[player].keys;
    const SDL_Scancode before = own[input];
    const int other = whoElseHas(controls, player, key);
    if (other >= 0) {
        if (before == SDL_SCANCODE_UNKNOWN) {
            return {.player = other, .is_refused = true};
        }
        std::ranges::replace(controls.players[other].keys, key, before);
    }
    const int left_without = before == SDL_SCANCODE_UNKNOWN ? inputWith(own, key) : -1;
    std::ranges::replace(own, key, before);
    own[input] = key;
    return {other, false, left_without};
}

PadTrade bindPad(PlayerControls& controls, int input, PadInput pad) {
    const bool is_for_camera = controls.right_stick != RIGHT_STICK_FIGHTS;
    if ((is_for_camera && isRightStick(pad)) || pad.button == SETTINGS_BUTTON) {
        return {.is_refused = true};
    }
    PadSet& pads = is_for_camera ? controls.camera_pad : controls.pad;
    const PadInput before = pads[input];
    const int left_without = !before.exists() ? inputWith(pads, pad) : -1;
    for (PadInput& one : pads) {  // Visual Studio 18's std::ranges::replace doesn't compile for three numbers in one
        one = one == pad ? before : one;
    }
    pads[input] = pad;
    return {false, left_without};
}

bool resetControls(Controls& controls, int player, bool takes_back) {
    PlayerControls& own = controls.players[player];
    const KeySet before = own.keys;
    own = defaultControls(player);
    bool has_all = true;
    for (int input = 0; input < N64_INPUT_COUNT; input++) {
        SDL_Scancode& key = own.keys[input];
        const int other = key != SDL_SCANCODE_UNKNOWN ? whoElseHas(controls, player, key) : -1;
        if (other < 0) {
            continue;
        }
        KeySet& others = controls.players[other].keys;
        const auto place = std::ranges::find(others, key);
        if (takes_back && before[input] != SDL_SCANCODE_UNKNOWN && before[input] == defaultControls(other).keys[place - others.begin()]) {
            *place = before[input];
        } else {
            has_all = false;
            key = hasKey(own, before[input]) ? SDL_SCANCODE_UNKNOWN : before[input];
        }
    }
    return has_all;
}

std::string writeControls(const Controls& controls) {
    std::string text;
    for (int player = 0; player < MAX_SCREEN_PLAYERS; player++) {
        const PlayerControls& own = controls.players[player];
        const std::string number = std::to_string(player + 1);
        for (int input = 0; input < N64_INPUT_COUNT; input++) {
            const std::string name = number + "_" + INPUTS[input].file_name;
            text += "key" + name + "=" + SDL_GetScancodeName(own.keys[input]) + "\n";
            text += "pad" + name + "=" + padToText(own.pad[input]) + "\n";
            text += "camera_pad" + name + "=" + padToText(own.camera_pad[input]) + "\n";
        }
        text += "rumble" + number + "=" + std::to_string(own.rumble) + "\n";
        text += "right_stick" + number + "=" + std::to_string(own.right_stick) + "\n";
        text += "mouse_look" + number + "=" + (own.has_mouse_look ? "1" : "0") + "\n";
    }
    return text;
}

void readControl(Controls& controls, const std::string& name, const std::string& value) {
    for (int player = 0; player < MAX_SCREEN_PLAYERS; player++) {
        PlayerControls& own = controls.players[player];
        const std::string number = std::to_string(player + 1);
        for (int input = 0; input < N64_INPUT_COUNT; input++) {
            const std::string input_name = number + "_" + INPUTS[input].file_name;
            if (name == "key" + input_name) {
                const SDL_Scancode key = SDL_GetScancodeFromName(value.c_str());
                if (key != SDL_SCANCODE_UNKNOWN || value.empty()) {
                    own.keys[input] = isReserved(key) ? SDL_SCANCODE_UNKNOWN : key;
                }
            } else if (name == "pad" + input_name) {
                padFromText(value, own.pad[input]);
            } else if (name == "camera_pad" + input_name) {
                PadInput pad = own.camera_pad[input];
                padFromText(value, pad);
                if (!isRightStick(pad)) {
                    own.camera_pad[input] = pad;
                }
            }
        }
        if (name == "rumble" + number) {
            own.rumble = SDL_clamp(SDL_atoi(value.c_str()), int(RUMBLE_OFF), int(RUMBLE_FULL));
        } else if (name == "right_stick" + number) {
            own.right_stick = SDL_clamp(SDL_atoi(value.c_str()), int(RIGHT_STICK_FIGHTS), int(RIGHT_STICK_CAMERA_FLIPPED));
        } else if (name == "mouse_look" + number) {
            own.has_mouse_look = value == "1";
        }
    }
}

void leaveTakenDefaults(Controls& controls, const std::function<bool(const std::string& name)>& is_in_file) {
    for (int player = 0; player < MAX_SCREEN_PLAYERS; player++) {
        PlayerControls& own = controls.players[player];
        const std::string name = std::to_string(player + 1) + "_" + INPUTS[LIGHTS_INPUT].file_name;
        SDL_Scancode& key = own.keys[LIGHTS_INPUT];
        const SDL_Scancode usual = std::exchange(key, SDL_SCANCODE_UNKNOWN);
        const bool is_free = hasKeys(own) && !hasKey(own, usual) && whoElseHas(controls, player, usual) < 0;
        key = is_in_file("key" + name) || is_free ? usual : SDL_SCANCODE_UNKNOWN;
        for (const auto& [kind, pads] : {std::pair{"pad", &own.pad}, std::pair{"camera_pad", &own.camera_pad}}) {
            if (!is_in_file(kind + name) && std::ranges::count(*pads, (*pads)[LIGHTS_INPUT]) > 1) {
                (*pads)[LIGHTS_INPUT] = {};
            }
        }
    }
}

void readOldControl(Controls& controls, const std::string& name, const std::string& value) {
    for (PlayerControls& own : controls.players) {
        for (int input = 0; input < N64_INPUT_COUNT; input++) {
            if (name == std::string("pad_") + INPUTS[input].file_name) {
                padFromText(value, own.pad[input]);
            }
        }
        if (name == "rumble") {
            own.rumble = value == "1" ? RUMBLE_FULL : RUMBLE_OFF;
        }
    }
}
