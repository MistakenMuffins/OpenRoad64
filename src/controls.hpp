#pragma once
#include <SDL3/SDL.h>

#include <array>
#include <string>

// Everything on an N64 controller, in the order the Controls screen shows it.
enum N64Input : int {
    N64_STICK_UP,
    N64_STICK_DOWN,
    N64_STICK_LEFT,
    N64_STICK_RIGHT,
    N64_A,
    N64_B,
    N64_Z,
    N64_START,
    N64_L,
    N64_R,
    N64_C_UP,
    N64_C_DOWN,
    N64_C_LEFT,
    N64_C_RIGHT,
    N64_DPAD_UP,
    N64_DPAD_DOWN,
    N64_DPAD_LEFT,
    N64_DPAD_RIGHT,
    N64_INPUT_COUNT,
};

// A gamepad button, or a stick or trigger pushed one way.
struct PadInput {
    SDL_GamepadButton button = SDL_GAMEPAD_BUTTON_INVALID;
    SDL_GamepadAxis axis = SDL_GAMEPAD_AXIS_INVALID;
    int direction = 0;  // of the axis: -1 or 1

    bool operator==(const PadInput&) const = default;
};

constexpr int MAX_SCREEN_PLAYERS = 4;  // at one PC: as many as a split screen has parts

constexpr SDL_JoystickID KEYS_AND_MOUSE = 0;  // the device in use, if it is no gamepad: none has that number

// What a player chose to ride with. Gamepads count from DEVICE_GAMEPAD on, in the order in which they were plugged in.
enum RideDevice : int { DEVICE_AUTOMATIC, DEVICE_KEYS, DEVICE_MOUSE, DEVICE_GAMEPAD };
constexpr int DEVICE_COUNT = DEVICE_GAMEPAD + MAX_SCREEN_PLAYERS;

enum Rumble : int { RUMBLE_OFF, RUMBLE_LIGHT, RUMBLE_MEDIUM, RUMBLE_FULL };
constexpr Uint32 RUMBLE_MS = 250;
Uint16 rumbleStrength(int rumble);  // for SDL

using KeySet = std::array<SDL_Scancode, N64_INPUT_COUNT>;  // SDL_SCANCODE_UNKNOWN where there is no key

// Which keys and which gamepad input stand for each N64 input, and how strongly his gamepad shakes.
struct PlayerControls {
    KeySet keys = {};
    std::array<PadInput, N64_INPUT_COUNT> pad;
    int rumble = RUMBLE_FULL;

    bool operator==(const PlayerControls&) const = default;
};

// Of everybody at this PC. Starts as the defaults: the first player has keys on the left of the keyboard and the second on
// the right, the others none. No key is there twice.
struct Controls {
    std::array<PlayerControls, MAX_SCREEN_PLAYERS> players;

    Controls();
    bool operator==(const Controls&) const = default;
};

bool hasKeys(const PlayerControls& controls);  // at least one

// If something else already uses it, the two trade places, so nothing is left without one.
struct KeyTrade {
    int player = -1;          // another one who had the key
    bool is_refused = false;  // he keeps it, because there was none to give him for it
};
KeyTrade bindKey(Controls& controls, int player, int input, SDL_Scancode key);
void bindPad(PlayerControls& controls, int input, PadInput pad);

// This player's defaults, but not the keys that another one uses by now. False if there were some. With `takes_back` he gets
// those back for which the other one gets his own back.
bool resetControls(Controls& controls, int player, bool takes_back);

// For the settings file: "key1_a=X" and "pad1_a=a" of the first player, "rumble1=3". They ignore what they don't know.
std::string writeControls(const Controls& controls);
void readControl(Controls& controls, const std::string& name, const std::string& value);
// From before each player had his own: "pad_a=a" and "rumble=1" were for all.
void readOldControl(Controls& controls, const std::string& name, const std::string& value);

// For the screen, in the chosen language.
std::string inputLabel(int input);  // with what it does in a race
std::string keyLabel(SDL_Scancode key);
std::string padLabel(PadInput pad);
std::string shoulderLabel(bool right);  // short, as it is printed on the gamepad
