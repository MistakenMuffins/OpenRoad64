// What the players chose on the page before a race, and who rides with what.
#pragma once
#include <SDL3/SDL.h>

#include <array>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "controls.hpp"
#include "core/text_id.hpp"
#include "game/world.hpp"

constexpr int MAX_SCREEN_PLAYERS = 4;  // at one PC: as many as a split screen has parts
constexpr int RIDER_CHOICES = 20;  // 10 men and 10 women, each with clothes for sports bikes and for cruisers

// Gamepads count from DEVICE_GAMEPAD on, in the order in which they were plugged in.
enum RideDevice : int { DEVICE_AUTOMATIC, DEVICE_KEYS_LEFT, DEVICE_KEYS_RIGHT, DEVICE_MOUSE, DEVICE_GAMEPAD };
constexpr int DEVICE_COUNT = DEVICE_GAMEPAD + MAX_SCREEN_PLAYERS;

struct PlayerChoice {
    TextId bike;
    int rider = 0;  // below RIDER_CHOICES
    int device = DEVICE_AUTOMATIC;
    std::string name;  // only for others, online
};

// What the page offers. Of the last one only the jumps are faked, see n64_jumps.hpp.
struct PhysicsChoice {
    int steps_per_second;
    bool has_n64_jumps = false;
    bool operator==(const PhysicsChoice&) const = default;
};
constexpr PhysicsChoice PHYSICS_CHOICES[] = {{17}, {20}, {25}, {30}, {40}, {50}, {60}, {60, true}};

struct RaceChoices {
    TextId track;
    GameMode mode = GameMode::THRASH;
    PhysicsChoice physics = {RaceRules{}.steps_per_second};
    Handling handling = Handling::ORIGINAL;
    int wheelie_steps = 60;  // see RaceRules: the N64 throws off whoever holds a wheelie
    std::optional<RaceLevel> level;  // nothing: that of the fastest bike, see raceLevel()
    int player_count = 1;
    bool has_own_windows = false;  // one for each player instead of a split screen
    std::array<PlayerChoice, MAX_SCREEN_PLAYERS> players;
};

// The level in whose shop the original has that bike. The tires, the lean springs and the grip follow from it.
RaceLevel shopLevel(const TextId& bike);
// The level chosen, or else that of the players' fastest bike.
RaceLevel raceLevel(const RaceChoices& choices);
std::string levelLabel(RaceLevel level);

RaceRules rulesOf(const RaceChoices& choices);
RiderFigure figureOf(const PlayerChoice& choice, const Content& content);

// What one player rides with.
struct PlayerDevices {
    std::array<bool, KEY_SET_COUNT> keys = {};
    bool mouse = false;
    std::vector<SDL_JoystickID> gamepads;

    bool hasNone() const { return !keys[0] && !keys[1] && !mouse && gamepads.empty(); }
};

// Somebody who plays alone and chose nothing can use the whole keyboard and every gamepad. Of several players those who
// chose something get that. The others get a gamepad each; if there are too few, the first ones share the keyboard.
std::vector<PlayerDevices> assignDevices(const RaceChoices& choices, std::span<const SDL_JoystickID> gamepads);
std::vector<SDL_JoystickID> connectedGamepads();

std::string deviceLabel(int device);
std::string devicesText(const PlayerDevices& devices, std::span<const SDL_JoystickID> gamepads);  // "Keyboard, Gamepad 1"
