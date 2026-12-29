// Zones: places in the world, put there by mods, that tell scripts who rides into them and out again. Nobody sees or touches
// one. The original has none.
#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <vector>

#include "core/text_id.hpp"
#include "game/core/vec.hpp"
#include "game/object_id.hpp"
#include "game/person_id.hpp"
#include "game/rider_id.hpp"
#include "game/vehicle_id.hpp"

struct World;

// An upright cylinder.
struct Zone {
    TextId id;       // several can have the same
    Vec3f position;  // the middle of its floor
    float radius = 1, height = 1;
};

// Those that scripts have made in this race, only for the PC that runs them.
struct ScriptZones {
    struct Entry {
        std::uint32_t number = 0;  // each has another one, also after some are gone
        Zone zone;
    };
    std::uint32_t last_number = 0;
    std::vector<Entry> all;
};

// The part of a straight way that is inside, from 0 to 1.
struct ZonePart {
    float from = 0, to = 1;
};
std::optional<ZonePart> partInside(const Zone& zone, const Vec3f& from, const Vec3f& to);

struct ZoneEvent {
    std::uint32_t zone = 0;  // in WorldMap::zones; behind those the numbers in ScriptZones begin
    RiderId rider = {};
    bool enters = true;  // else he leaves
    // Instead of a rider, if everything is watched:
    VehicleId vehicle = {};
    PersonId person = {};
    ObjectId object = {};
    Zone where = {};  // the zone itself, as a script may have removed it since
};

// Only for whoever runs the scripts, once after each step. It looks at the whole way since the last step, so nobody is too
// fast for a thin zone: he enters and leaves it in one step then.
class ZoneWatch {
public:
    void startRace() { m_known.clear(); }
    // In the order in which each rider meets them. Whoever begins inside of one enters it.
    // `watches_all`: also vehicles, people and objects, after the riders. That takes longer. Whoever is gone from the race, or inside of a
    // zone that is gone, isn't said to leave.
    std::vector<ZoneEvent> step(const World& world, const std::vector<Zone>& zones, bool watches_all = false);

private:
    struct Known {
        Vec3f place;
        std::vector<std::uint32_t> inside;  // zones
        std::uint32_t last_round = 0;
    };
    struct Seen {
        std::uint32_t number;
        const Zone* zone;
    };
    // `who` says who it is, `key` too: their kind and the two numbers of their ID.
    void watch(const std::array<std::uint32_t, 3>& key, const Vec3f& place, const ZoneEvent& who, const std::vector<Seen>& zones, std::vector<ZoneEvent>& events);

    std::map<std::array<std::uint32_t, 3>, Known> m_known;
    std::uint32_t m_round = 0;
};
