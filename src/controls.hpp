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

// Which key and which gamepad input stand for each N64 input. Starts as the defaults.
struct Controls {
    std::array<SDL_Scancode, N64_INPUT_COUNT> keys;
    std::array<PadInput, N64_INPUT_COUNT> pad;

    Controls();
    bool operator==(const Controls&) const = default;
};

// If something else already uses it, the two trade places, so nothing is left without one.
void bindKey(Controls& controls, int input, SDL_Scancode key);
void bindPad(Controls& controls, int input, PadInput pad);

// For the settings file: "key_a=X", "pad_a=a". readControl() ignores what it doesn't know.
std::string writeControls(const Controls& controls);
void readControl(Controls& controls, const std::string& name, const std::string& value);

// For the screen, in the chosen language.
std::string inputLabel(int input);
std::string keyLabel(SDL_Scancode key);
std::string padLabel(PadInput pad);
