// A race as bytes. A World without its Content is cut into parts: the race itself, what stands around it, and one part for
// each rider, each vehicle, each person and each shared value. A part holds everything that carries over from one step to the next, to the last bit:
// whoever has the parts and rides on from there gets the very same race.
//
// The host compares the parts after a step with those before the next one. So scripts, the console and players who come and
// go may change the World as they like, without a thought for the network: what differs is sent.
//
// A new member of Bike, Rider and so on has to be added to its list in world_parts.cpp, or that doesn't compile.
#pragma once

#include <compare>
#include <map>
#include <optional>

#include "assets/world_map.hpp"
#include "game/world.hpp"
#include "net/bytes.hpp"

enum class PartKind : std::uint8_t { RACE, OBJECTS, RIDER, VALUE, VEHICLE, PERSON, SIGNALS, CUES, OBJECT, PUSH_FIELDS, TAKEN_THINGS };

struct PartKey {
    PartKind kind = PartKind::RACE;
    std::uint32_t slot = 0;  // of a RIDER, a VEHICLE, a PERSON or an OBJECT
    TextId name = {};        // of a VALUE
    auto operator<=>(const PartKey&) const = default;
};

using WorldParts = std::map<PartKey, Bytes>;

// No limits of the game's design. They stop one bad packet from filling the memory.
constexpr std::uint32_t MAX_RIDER_SLOT = 10000;
constexpr std::size_t MAX_PART = 1024 * 1024;

WorldParts partsOf(const World& world);
// One of them; empty if there is no such thing in the World.
Bytes partOf(const World& world, const PartKey& key);
// Puts one into a World. Empty: takes that thing out of it. False if the bytes make no sense, and then the World may be half
// changed. Numbers that name something else are checked by isWhole(), once all parts are there.
bool setPart(World& world, const PartKey& key, const Bytes& part);
// Whether stepRace() can work with it: everything that it uses as an index names something, and the content that the race
// needs is there.
bool isWhole(const World& world, const WorldMap& map);

// Of all that moves; not of the shared values, which may be too long to be sent.
std::uint32_t checksumOf(const WorldParts& parts);
// Of the bikes, the tracks and the rules of the ride: the same on every PC, or a race would go another way there.
std::uint32_t checksumOf(const Content& content);

// What turns one part into another. Short if they are much the same, or much of the part is 0.
Bytes packChange(const Bytes& before, const Bytes& after);
std::optional<Bytes> applyChange(const Bytes& before, std::span<const std::uint8_t> change);
