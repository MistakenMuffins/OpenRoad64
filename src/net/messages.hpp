// What host and clients tell each other inside DATA packets.
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "game/world.hpp"
#include "mods/race_scripts.hpp"
#include "net/bytes.hpp"

constexpr std::uint32_t SNAPSHOT_STEPS = 2;   // a snapshot every 2nd step, 30 a second
constexpr std::uint32_t MAX_REWIND = 45;      // steps that the host looks back for an attack: 750 ms
constexpr std::uint32_t STEP_HISTORY = 128;   // steps of input and movement kept on each side
constexpr float VIEW_UNITS = 64;              // how far a player looked back is sent in 1/64 steps

// No limits of the game's design. They stop one bad packet from filling the memory.
constexpr std::size_t MAX_LOCAL_PLAYERS = 16;  // on one connection
constexpr std::uint32_t MAX_RIDER_SLOT = 100000;
constexpr std::uint32_t MAX_SENT_NAMES = 10000;
constexpr std::uint32_t MAX_SENT_MODS = 1024;

// "Rider" in these lists is its slot and generation. A "name number" stands for a TextId that a
// NAME message sent before: the 1st is 0. Steps are the host's, which count on through all races.
enum class HostMessage : std::uint8_t {
    WELCOME,            // rejoin key u64, number of mods var
    MOD_ENTRY,          // ID, version u32, size u32, hash
    MOD_DATA,           // mod var, the next piece of it
    EVERYTHING,         // forget names, riders and values: all of them follow now
    NAME,               // a TextId or nothing, which gets the next number
    RACE,               // a race begins or ends: its number u32, step it began u32, running u8, track's name number
    RIDER,              // new or changed: rider, bike's name number, name, status
    RIDER_STATUS,       // rider, status: control u8, health f32, score u32, finish step u32
    RIDER_REMOVED,      // rider
    YOUR_RIDERS,        // one rider for each local player
    SKY,                // weather u8, sun height f32
    SHARED_VALUE,       // name number, type u8 (its place in SharedValue), value
    SHARED_VALUE_GONE,  // name number
    HIT,                // number u32, race's step u32, attacker, victim
};
enum class ClientMessage : std::uint8_t {
    MOD_REQUEST,  // mod var
    READY,        // has every mod: count u8, then name and bike's TextId (or nothing) for each local player
};

struct RiderWish {
    std::string name;
    TextId bike;  // the race's first bike, if it has no such one
};

struct Hit {
    std::uint32_t number = 0;  // 1, 2, 3... since the host began
    std::uint32_t step = 0;    // of the race
    RiderId attacker;
    RiderId victim;
    bool operator==(const Hit&) const = default;
};

using MakeScripts = std::function<std::unique_ptr<RaceScripts>()>;

// One player's input with what the host needs to judge it.
struct SeenInput {
    RiderInput input;
    // Only for attacks: how many steps older the news from the host was that the player had by then.
    float looked_back = 0;
};

ByteWriter beginMessage(HostMessage kind);
ByteWriter beginMessage(ClientMessage kind);

void writeRiderId(ByteWriter& writer, RiderId id);
RiderId readRiderId(ByteReader& reader);

// Whatever isn't a letter in proper UTF-8 is taken out, and what is too long is cut. For every name
// from another PC and from a script, before it is shown, logged or sent on.
std::string cleanName(std::string_view name);

// Steer, pitch, drive, throttle, buttons with the attack as the highest bit; for an attack also how far back
// and the target. Whatever comes in is a possible input, except that the target may be nobody.
void writeInput(ByteWriter& writer, const SeenInput& seen);
SeenInput readInput(ByteReader& reader);

// The body of an input packet: newest step u32, steps u8, players u8, then for each step, newest
// first, and each player: what writeInput writes.
// `steps[i]` belongs to `newest_step - i`. The oldest are left out if the packet gets full.
ByteWriter writeInputs(std::uint32_t newest_step, std::span<const std::vector<SeenInput>* const> steps);

// --- Snapshots. Every packet makes sense alone: when a race needs several, losing one costs the
// riders in it one update and nothing else. ---

struct SnapshotStart {
    std::uint32_t step = 0;
    std::uint32_t race = 0;  // riders of another race are meant if it isn't the one we know
    std::uint8_t part = 0;
    std::uint8_t parts = 1;
    std::uint32_t newest_input = 0;  // the client's newest one when this was sent
    std::int16_t input_lead = 0;     // how many steps early that one came; below 1 is too late
    struct OwnRider {
        RiderMotion motion;  // exact, so that an undisturbed prediction matches to the bit
        std::uint32_t place = 0;
    };
    std::vector<OwnRider> own;  // one for each local player
};

struct SnapshotRider {
    RiderId id;
    RiderMotion motion;  // rounded: 1/256 m
    std::uint32_t place = 0;
};

void writeSnapshotStart(ByteWriter& writer, const SnapshotStart& start);
bool readSnapshotStart(ByteReader& reader, SnapshotStart& start);
void writeSnapshotRider(ByteWriter& writer, const SnapshotRider& rider);
bool readSnapshotRider(ByteReader& reader, SnapshotRider& rider);

bool isSameMotion(const RiderMotion& a, const RiderMotion& b);
bool isFiniteMotion(const RiderMotion& motion);
// Between two moments: 0 is the first, 1 the second.
RiderMotion blendMotion(const RiderMotion& first, const RiderMotion& second, float part);
