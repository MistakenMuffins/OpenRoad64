// What the players chose on the page before a race, and who rides with what.
#pragma once
#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "controls.hpp"
#include "core/text_id.hpp"
#include "game/riders/pick.hpp"
#include "game/world.hpp"
#include "settings.hpp"

constexpr int RIDER_CHOICES = 20;  // 10 men and 10 women, each with clothes for sports bikes and for cruisers

struct PlayerChoice {
    TextId bike;
    int rider = 0;  // below RIDER_CHOICES
    int device = DEVICE_AUTOMATIC;
    std::string name;  // only for others, online
    Weapon weapon = Weapon::NONE;  // to begin with; NONE: what the level and the mode give everybody
};

// The computer's police: so many riders at once, and so many that come for each kilometre.
struct PoliceChoice {
    int most_riders = 0;
    float per_km = 0;
    bool operator==(const PoliceChoice&) const = default;
};
// So many of them with as many for each kilometre as goes with that: up to three as in the original.
PoliceChoice usualPolice(int most_riders);

// What the page offers. Of the last one only the jumps are faked, see n64_jumps.hpp.
struct PhysicsChoice {
    int steps_per_second;
    bool has_n64_jumps = false;
    bool operator==(const PhysicsChoice&) const = default;
};
constexpr PhysicsChoice PHYSICS_CHOICES[] = {{17}, {20}, {25}, {30}, {40}, {50}, {60}, {60, true}};

// What the player brings to a race of the Big Game, and what is special about it.
struct BigGameRide {
    std::string name;  // of the player
    Gang gang = Gang::NONE;
    RiderGroups riders{};
    EnumArray<std::uint8_t, Weapon, WEAPON_COUNT> weapons;
    Weapon in_hand = Weapon::HANDS;
    bool has_bananas = true;
};

struct RaceChoices {
    TextId track;
    GameMode mode = GameMode::THRASH;
    PhysicsChoice physics = {RaceRules{}.steps_per_second};
    Handling handling = Handling::ORIGINAL;
    int wheelie_steps = 60;  // see RaceRules: the N64 throws off whoever holds a wheelie
    ComputerRiders computer_riders = {10};
    // How many come for each kilometre. Nothing: as many as the original has, see originalVehicles() and so on.
    std::optional<float> vehicles_per_km;
    std::optional<float> people_per_km;
    std::optional<PoliceChoice> police;
    // Nothing: another one in every race, see drawSky(). The page of a race begins with that.
    std::optional<float> sun_height = RaceRules{}.sun_height;
    std::optional<Weather> weather = Weather{};  // the same
    // How long a day takes, and after how long other weather comes; 0: never. Nothing: only in a free roam, see rulesOf().
    std::optional<float> day_minutes;
    std::optional<float> weather_minutes;
    std::optional<RaceLevel> level;  // nothing: that of the fastest bike, see raceLevel()
    int player_count = 1;
    bool is_count_fixed = false;  // the host of an online game has been told
    bool has_own_windows = false;  // one for each player instead of a split screen
    std::array<PlayerChoice, MAX_SCREEN_PLAYERS> players;
    // Who that is: each keeps his number when he moves up, and whoever comes new gets a new one. So a race knows its
    // players again after some have been added or removed for the next one.
    std::array<int, MAX_SCREEN_PLAYERS> persons = {0, 1, 2, 3};
    int next_person = MAX_SCREEN_PLAYERS;
    std::optional<BigGameRide> big_game;  // nothing: any other race
    std::optional<int> demo;  // the title's race, which only computer riders ride. Its number, from 0
};

// Those after him move up, with all that they have chosen and their controls. Not for the only one.
void removePlayer(RaceChoices& choices, Controls& controls, int player);

// How many players there are and what each rides with, from the settings file and for it.
void takePlayersFrom(const Settings& settings, RaceChoices& choices);
void putPlayersInto(Settings& settings, const RaceChoices& choices);

// The level in whose shop the original has that bike. The tires, the lean springs and the grip follow from it.
RaceLevel shopLevel(const TextId& bike);
// The tracks of that level's races in Thrash, in their order. Tracks that the original doesn't have come after its own, on
// every level from 1 to 5. Not the arenas.
std::vector<TextId> levelTracks(RaceLevel level, std::span<const TextId> roads);
// The level chosen, or else that of the players' fastest bike. Where they are the police it is the one for that.
RaceLevel raceLevel(const RaceChoices& choices);
std::string levelLabel(RaceLevel level);
std::string modeLabel(GameMode mode);

// How many vehicles for each kilometre the original has in such a race. For one player that is what it chooses at first of
// 0, 1.5, 5 and 9; several have the only number that they can choose besides none, which is less with more views. Its
// circuits have none. Online counts as two players, as every PC has few views to draw. A free roam is ours and has some of both.
float originalVehicles(const RaceChoices& choices);
// The same for the people at the road: 1 for one player, who can choose 0, 1, 2.5 and 3. Several have none, but for a ped
// hunt: 6, as with the N64's Expansion Pak (2 without).
float originalPeople(const RaceChoices& choices);
// And the police: one at a time and 0.2 for each kilometre for one player, who can also choose 0, 2 with 0.25 and 3 with 1.
// Several never have any.
PoliceChoice originalPolice(const RaceChoices& choices);

// Where the time or the weather is left to chance they are the usual ones here, as nothing has been drawn yet.
RaceRules rulesOf(const RaceChoices& choices);
// Draws what is left to chance: one of dayTimes() and one of weatherKinds(). For each start of a race.
void drawSky(RaceRules& rules, bool draws_time, bool draws_weather, std::uint32_t seed);
RiderFigure figureOf(const PlayerChoice& choice, const Content& content);

// What one player rides with.
struct PlayerDevices {
    std::array<bool, MAX_SCREEN_PLAYERS> keys = {};  // whose keys: his own, and maybe those of somebody who doesn't need them
    bool mouse = false;
    std::vector<SDL_JoystickID> gamepads;

    bool hasKeys() const { return std::ranges::find(keys, true) != keys.end(); }
    bool hasNone() const { return !hasKeys() && !mouse && gamepads.empty(); }
};

// Somebody who plays alone and chose nothing can use every gamepad and the whole keyboard: also the second player's keys. Of
// several players those who chose something get that. The others get a gamepad each; if there are too few, the first ones
// share the keyboard. Whoever has no keys of his own gets the first or second player's there, if those don't need them.
std::vector<PlayerDevices> assignDevices(const RaceChoices& choices, const Controls& controls, std::span<const SDL_JoystickID> gamepads);
std::vector<SDL_JoystickID> connectedGamepads();

std::string deviceLabel(int device);
std::string devicesText(const PlayerDevices& devices, std::span<const SDL_JoystickID> gamepads);  // "Keyboard, Gamepad 1"
