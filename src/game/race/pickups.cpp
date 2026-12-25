#include "game/race/pickups.hpp"

#include <cmath>

#include "game/race/racer_info.hpp"
#include "game/race/rules.hpp"

namespace {

constexpr float SPAWN_STEP = 1000;   // metres
constexpr float SPAWN_AHEAD = 350;   // of the leading player
constexpr int EXTRA = 3;             // more than there were at the start

bool isNearTrack(const TrackPath& path, const Vec2f& place) {
    constexpr float NEAR = 400;
    for (int curve = 0; curve < path.nodeCount() - 2; curve += 2) {
        Vec2f normal = RR_bezier2Normal(path.nodeCurve(curve), 0);
        Vec2f out;
        int node = curve > 0 ? curve - 2 : 0;
        float dist = 0;
        float t = 0;
        if (RR_pathNodesCrossFar(path, place, node, dist, t, out, normal) && std::fabs(dist) < NEAR) {
            return true;
        }
    }
    return false;
}

// None that would do nothing where everybody hits harder already.
PickupKind anyKind(World& world) {
    const auto pick = [&](PickupKind first, int count) { return static_cast<PickupKind>(static_cast<int>(first) + RR_randI(world.random, count)); };
    switch (world.race.everybodys_power) {
        case PowerUp::QUAD_DAMAGE: return pick(PickupKind::REPAIR, 14);
        case PowerUp::DOUBLE_DAMAGE: return pick(PickupKind::QUAD_DAMAGE, 15);
        default: break;
    }
    const PickupKind kind = pick(PickupKind::DOUBLE_DAMAGE, PICKUP_KIND_COUNT);
    const GameMode mode = world.rules.mode;
    const bool has_repairs = mode != GameMode::PED_HUNT && mode != GameMode::DEATHMATCH && mode != GameMode::TAG && mode != GameMode::COP;
    return kind == PickupKind::REPAIR && !has_repairs ? PickupKind::QUAD_DAMAGE : kind;
}

}  // namespace

// Left out: before level 5 of the Big Game there are no bananas.
void RR_pickupsPlace(Ride& ride) {
    World& world = ride.world;
    RaceState& race = world.race;
    race.pickups.clear();
    for (const PickupPlace& place : ride.ground.map.pickup_places) {
        // Here everybodys_power is what the original's cheats are, but not what the mode TAG adds.
        const PowerUp power = world.rules.everybodys_power;
        const bool is_useless = (place.kind == PickupKind::DOUBLE_DAMAGE && power != PowerUp::NONE) || (place.kind == PickupKind::QUAD_DAMAGE && power == PowerUp::QUAD_DAMAGE);
        if (!is_useless && isNearTrack(ride.path, {place.position.x, place.position.y})) {
            race.pickups.push_back(place);
        }
    }
    race.most_pickups = static_cast<int>(race.pickups.size());
    if (playerCount(world) >= 2 || world.rules.mode == GameMode::COP) {
        race.most_pickups += EXTRA;
    }
}

void planPickups(Ride& ride) {
    RaceState& race = ride.world.race;
    race.spawns_pickups = playerCount(ride.world) >= 2 || ride.world.rules.mode == GameMode::COP;
    if (race.spawns_pickups) {
        race.next_pickup_dist = RR_randF(ride.world.random, 100) + SPAWN_AHEAD;
    }
}

void spawnPickups(Ride& ride, float leader_dist) {
    constexpr int MOST_AT_ONCE = 3;
    RaceState& race = ride.world.race;
    if (!race.spawns_pickups) {
        return;
    }
    for (int i = 0; i < MOST_AT_ONCE && race.next_pickup_dist < leader_dist; i++) {
        RR_pickupSpawn(ride, SPAWN_AHEAD + leader_dist);
        race.next_pickup_dist = i + 1 == MOST_AT_ONCE ? leader_dist + SPAWN_STEP : race.next_pickup_dist + SPAWN_STEP;
    }
}

Vec3f RR_pickupSpot(Ride& ride, float dist) {
    constexpr float BESIDE = 5.5f;
    constexpr float ABOVE_GROUND = 1;
    constexpr float SEARCH_FROM = -1000;
    int node = 0;
    float t = 0;
    RR_racerInfoPlaceAt(ride.path, dist, {}, node, t);
    const Bezier2 curve = ride.path.nodeCurve(node);
    Vec2f place = RR_bezier2Point(curve, t);
    const Vec2f normal = RR_bezier2Normal(curve, t);
    const float offset = RR_randF(ride.world.random, 2 * BESIDE) - BESIDE;
    place.x += offset * normal.x;
    place.y += offset * normal.y;
    GroundPoint point;
    point.x = place.x * GROUND_UNITS_PER_METRE;
    point.y = place.y * GROUND_UNITS_PER_METRE;
    point.z = SEARCH_FROM;
    RR_objUpdateGround(ride.ground, point);
    return {place.x, place.y, point.z / GROUND_UNITS_PER_METRE + ABOVE_GROUND};
}

void RR_pickupSpawn(Ride& ride, float dist) {
    RaceState& race = ride.world.race;
    if (static_cast<int>(race.pickups.size()) < race.most_pickups) {
        const Vec3f spot = RR_pickupSpot(ride, dist);
        race.pickups.push_back({anyKind(ride.world), spot});
    }
}
