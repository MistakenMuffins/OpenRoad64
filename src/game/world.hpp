// The race itself. Everything that decides a race is in one World, which is passed to the functions
// that need it. Nothing here knows about networks, windows or the time of day outside the game, so
// a player's PC can re-run a few steps, and a test can run two races side by side.
//
// So that a copy of the World is the whole race, also for save states later:
//   - whatever carries over from one step to the next is in here, never in a global or a static;
//   - things refer to each other by ID, never by pointer;
//   - random numbers that change the race come from World::random. Sounds and particles have their own.
#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <variant>

#include "core/slot_list.hpp"
#include "core/text_id.hpp"
#include "game/core/random.hpp"
#include "game/core/vec.hpp"

constexpr int STEPS_PER_SECOND = 60;
constexpr float STEP_SECONDS = 1.0f / STEPS_PER_SECOND;

// Both are sent to every player.
constexpr std::size_t MAX_RIDER_NAME = 64;          // bytes
constexpr std::size_t MAX_SHARED_TEXT = 16 * 1024;  // bytes in one shared value

// --- What there is to ride: filled by the base game and the mods before a race ---

struct BikeKind {
    std::string name_key;  // for langText()
    float top_speed = 60;
    float acceleration = 12;
};

struct TrackKind {
    std::string name_key;
    float length = 5000;
};

struct Content {
    ContentList<BikeKind> bikes;
    ContentList<TrackKind> tracks;
};

// --- The race ---

enum class RiderControl : std::uint8_t { PLAYER, COMPUTER };
enum class Weather : std::uint8_t { CLEAR, RAIN, SNOW };

// How many there are, for checking what comes from other PCs. Scripts need the names of new values too.
constexpr int RIDER_CONTROL_COUNT = 2;
constexpr int WEATHER_COUNT = 3;

struct Rider;
using RiderId = Id<Rider>;

// What a player does in one step, from any device or over the network.
struct RiderInput {
    std::int8_t steer = 0;  // -127 left to 127 right
    std::int8_t drive = 0;  // -127 full brake to 127 full throttle
    bool attack = false;
    RiderId target;  // who the attack was aimed at, as the player saw it
    bool operator==(const RiderInput&) const = default;
};

// The part of a rider that moves: what a client predicts and snapshots carry.
struct RiderMotion {
    Vec3f position;  // stand-in road: x is across, y along it, z up
    float speed = 0;
    float side_speed = 0;
    std::uint8_t attack_wait = 0;  // steps until the next attack
    std::uint8_t stun = 0;         // steps without control
};

struct Rider {
    std::string name;
    TextId bike;
    RiderControl control = RiderControl::COMPUTER;
    RiderMotion motion;
    float health = 100;
    std::uint32_t finish_step = 0;  // 0 while still racing
    std::uint32_t place = 0;        // from 1
    std::uint32_t score = 0;
};

// The sky can change the race, such as a wet road, so the host decides it for everyone.
struct Sky {
    Weather weather = Weather::CLEAR;
    float sun_height = 45;  // degrees above the horizon
    bool operator==(const Sky&) const = default;
};

// A value that a mod shares with all players, named "my_mod:laps_left".
using SharedValue = std::variant<bool, double, std::string>;

// What a script or the host asked for. It waits for the end of the step, because whoever asked may
// still be using the race.
struct RaceRequest {
    std::optional<TextId> change_to;  // a track; nothing: leave the race
};

struct World {
    Content content;
    TextId track;
    bool is_running = false;
    std::uint32_t step = 0;  // steps done since the race began
    SlotList<Rider> riders;
    Sky sky;
    std::map<TextId, SharedValue> shared_values;
    std::optional<RaceRequest> request;
    Random random;
};

// Starts a race on that track with nobody in it yet. False if there is no such track.
bool startRace(World& world, const TextId& track);

// Adds a rider behind the others. Nobody, if there is no such bike.
RiderId addRider(World& world, const std::string& name, const TextId& bike, RiderControl control);

void addDamage(Rider& rider, float amount);
void setHealth(Rider& rider, float health);  // 0 to 100

// Ends or changes the race if somebody asked for it. Call it between steps. True if it did; every
// RiderId from before is then gone.
bool applyRaceRequest(World& world);
