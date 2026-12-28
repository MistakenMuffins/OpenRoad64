// Zones: places in the world, put there by mods, that tell scripts who rides into them and out again. Nobody sees or touches
// one. The original has none.
#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <utility>
#include <vector>

#include "core/text_id.hpp"
#include "game/core/vec.hpp"
#include "game/rider_id.hpp"

struct World;

// An upright cylinder.
struct Zone {
    TextId id;       // several can have the same
    Vec3f position;  // the middle of its floor
    float radius = 1, height = 1;
};

// The part of a straight way that is inside, from 0 to 1.
struct ZonePart {
    float from = 0, to = 1;
};
std::optional<ZonePart> partInside(const Zone& zone, const Vec3f& from, const Vec3f& to);

struct ZoneEvent {
    std::uint32_t zone = 0;  // in WorldMap::zones
    RiderId rider;
    bool enters = true;  // else he leaves
};

// Only for whoever runs the scripts, once after each step. It looks at the whole way since the last step, so nobody is too
// fast for a thin zone: he enters and leaves it in one step then.
class ZoneWatch {
public:
    void startRace() { m_riders.clear(); }
    // In the order in which each rider meets them. Whoever begins inside of one enters it.
    std::vector<ZoneEvent> step(const World& world, const std::vector<Zone>& zones);

private:
    struct Known {
        Vec3f place;
        std::vector<std::uint32_t> inside;  // zones
    };
    std::map<std::uint32_t, std::pair<RiderId, Known>> m_riders;  // by slot
};
