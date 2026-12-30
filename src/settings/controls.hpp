// Which keys and gamepad inputs stand for those of an N64 controller, for each player at this PC, and the keys that the program
// keeps for itself.
#pragma once
#include <SDL3/SDL.h>

#include <array>
#include <functional>
#include <string>

// Everything on an N64 controller, and what it had no button for.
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
    LIGHTS_INPUT,  // ours: those of the own bike
    N64_INPUT_COUNT,
};

// A gamepad button, or a stick or trigger pushed one way. As it begins it is nothing at all.
struct PadInput {
    SDL_GamepadButton button = SDL_GAMEPAD_BUTTON_INVALID;
    SDL_GamepadAxis axis = SDL_GAMEPAD_AXIS_INVALID;
    int direction = 0;  // of the axis: -1 or 1

    bool exists() const { return button != SDL_GAMEPAD_BUTTON_INVALID || axis != SDL_GAMEPAD_AXIS_INVALID; }
    bool operator==(const PadInput&) const = default;
};

// "a", "leftshoulder"; a stick or trigger ends in its direction: "leftx-". Nothing at all is "", and so is what there isn't.
std::string padToText(PadInput pad);
PadInput padFromText(const std::string& text);

constexpr int MAX_SCREEN_PLAYERS = 4;  // at one PC: as many as a split screen has parts

constexpr SDL_JoystickID KEYS_AND_MOUSE = 0;  // the device in use, if it is no gamepad: none has that number

// These open the settings and close them again, everywhere. So nothing else can be put on them.
constexpr SDL_Scancode SETTINGS_KEY = SDL_SCANCODE_F1;
constexpr SDL_GamepadButton SETTINGS_BUTTON = SDL_GAMEPAD_BUTTON_BACK;
bool opensSettings(const SDL_Event& event);
// And this one the debug panel, during a race.
constexpr SDL_Scancode DEBUG_KEY = SDL_SCANCODE_F3;
bool opensDebug(const SDL_Event& event);
// And this one all bikes' lights, for testing them: otherwise only mods do that.
constexpr SDL_Scancode LIGHTS_KEY = SDL_SCANCODE_F4;
bool switchesLights(const SDL_Event& event);
// One of these three, which no player can ride with.
bool isReserved(SDL_Scancode key);

// What a player chose to ride with. Gamepads count from DEVICE_GAMEPAD on, in the order in which they were plugged in.
enum RideDevice : int { DEVICE_AUTOMATIC, DEVICE_KEYS, DEVICE_MOUSE, DEVICE_GAMEPAD };
constexpr int DEVICE_COUNT = DEVICE_GAMEPAD + MAX_SCREEN_PLAYERS;

enum Rumble : int { RUMBLE_OFF, RUMBLE_LIGHT, RUMBLE_MEDIUM, RUMBLE_FULL };
// What a player's right stick is for. With the camera on it he has a layout of his own: see PlayerControls.
enum RightStick : int { RIGHT_STICK_FIGHTS, RIGHT_STICK_CAMERA, RIGHT_STICK_CAMERA_FLIPPED };

constexpr Uint32 RUMBLE_MS = 250;
Uint16 rumbleStrength(int rumble);  // for SDL

using KeySet = std::array<SDL_Scancode, N64_INPUT_COUNT>;  // SDL_SCANCODE_UNKNOWN where there is no key

using PadSet = std::array<PadInput, N64_INPUT_COUNT>;

// Which keys and which gamepad input stand for each N64 input, how strongly his gamepad shakes, and what its right stick does.
struct PlayerControls {
    KeySet keys = {};
    PadSet pad;         // while the right stick fights, as the C buttons do
    // While it is for the camera, and never has anything on it: the C buttons are X, Y, B and the right shoulder button. The N64's
    // B is on nothing then: it is a second brake.
    PadSet camera_pad;
    int rumble = RUMBLE_LIGHT;
    int right_stick = RIGHT_STICK_CAMERA;
    // The mouse belongs to the ride: it turns the camera and fights, instead of steering or only being for menus. It is one
    // for all, so it counts for one player: see RaceInput::whoLooksWithMouse(). The first one begins with it.
    bool has_mouse_look = false;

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

constexpr bool isRightStick(const PadInput& pad) { return pad.axis == SDL_GAMEPAD_AXIS_RIGHTX || pad.axis == SDL_GAMEPAD_AXIS_RIGHTY; }
// The gamepad's layout that counts now.
inline const PadSet& padsInUse(const PlayerControls& controls) { return controls.right_stick == RIGHT_STICK_FIGHTS ? controls.pad : controls.camera_pad; }

// If something else already uses it, the two trade places.
struct KeyTrade {
    int player = -1;          // another one who had the key
    bool is_refused = false;  // he keeps it, because there was none to give him for it; or it is one of the keys above
    int left_without = -1;    // the player's own input that had it and now has none, as there was none to give for it
};
KeyTrade bindKey(Controls& controls, int player, int input, SDL_Scancode key);
// Into the layout that counts now. Refused, and nothing changes, for the right stick while it is for the camera, and for
// SETTINGS_BUTTON.
struct PadTrade {
    bool is_refused = false;
    int left_without = -1;  // as with a key
};
PadTrade bindPad(PlayerControls& controls, int input, PadInput pad);

// This player's defaults, but not the keys that another one uses by now. False if there were some. With `takes_back` he gets
// those back for which the other one gets his own back.
bool resetControls(Controls& controls, int player, bool takes_back);

// For the settings file: "key1_a=X" and "pad1_a=a" of the first player, "camera_pad1_a=a", "rumble1=3", "right_stick1=0", "mouse_look1=0". They ignore what they don't know.
std::string writeControls(const Controls& controls);
void readControl(Controls& controls, const std::string& name, const std::string& value);
// Once the whole file is read. One from before LIGHTS_INPUT leaves it on its defaults, but not where a player has put them on something
// else, nor a key for one who has none. `is_in_file` says whether the file has a line of that name.
void leaveTakenDefaults(Controls& controls, const std::function<bool(const std::string& name)>& is_in_file);
// From before each player had his own: "pad_a=a" and "rumble=1" were for all.
void readOldControl(Controls& controls, const std::string& name, const std::string& value);
