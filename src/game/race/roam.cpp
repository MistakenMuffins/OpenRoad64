#include "game/race/roam.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>
#include <vector>

#include "game/core/angles.hpp"
#include "game/core/numbers.hpp"
#include "game/people/spawn.hpp"
#include "game/physics/rider_step.hpp"
#include "game/race/pickups.hpp"
#include "game/race/race.hpp"
#include "game/race/racer_info.hpp"
#include "game/race/road_map.hpp"
#include "game/riders/cpu_rider.hpp"
#include "game/things/seats.hpp"
#include "game/traffic/spawn.hpp"

namespace {

const RoadMap* roadsOf(const World& world) {
    const RoadMap* const roads = world.content.road_map.get();
    return roads != nullptr && !roads->empty() ? roads : nullptr;
}

Vec2f toRight(const Vec2f& along) { return {along.y, -along.x}; }
// So many metres to the right of somebody who goes that way.
Vec2f beside(const Vec2f& place, const Vec2f& along, float metres) { return {place.x + along.y * metres, place.y - along.x * metres}; }

// --- Heights ---

// The roads are flat lines on the map, so the ground has to tell how high they are.
constexpr float SAME_HEIGHT = 1;  // metres

bool isRoad(Surface surface) { return surface == Surface::ROAD || surface == Surface::DIRT_ROAD; }

// Nothing where one road leads over another: the map doesn't say which of them is which.
std::optional<float> onlyRoadHeight(const Ground& ground, const Vec2f& place) {
    std::optional<float> height;
    for (const GroundLevel& level : groundLevels(ground, place.x, place.y)) {
        if (!isRoad(level.surface)) {
            continue;
        }
        if (height && std::fabs(*height - level.height) > SAME_HEIGHT) {
            return std::nullopt;
        }
        height = level.height;
    }
    return height;
}

// Of a road if there is one, else of anything dry, unless it has to be a road.
std::optional<float> nearestHeight(const Ground& ground, const Vec2f& place, float height, bool only_road = false) {
    std::optional<GroundLevel> best;
    for (const GroundLevel& level : groundLevels(ground, place.x, place.y)) {
        if (level.surface == Surface::WATER || (only_road && !isRoad(level.surface))) {
            continue;
        }
        const bool is_nearer = !best || std::fabs(level.height - height) < std::fabs(best->height - height);
        if (!best || isRoad(level.surface) > isRoad(best->surface) || (isRoad(level.surface) == isRoad(best->surface) && is_nearer)) {
            best = level;
        }
    }
    return best ? std::optional(best->height) : std::nullopt;
}

// --- Who comes and goes ---

constexpr float NEAREST = 350;        // metres from every player: as far as the original's come ahead of the leader
constexpr float NEAREST_FIRST = 150;  // before the ride begins; cars don't get to the start until then
constexpr float NEAREST_FIRST_PERSON = 30;
constexpr float REACH = 550;
constexpr float LEAVES = 700;
constexpr float CHECKS_PER_SECOND = 4;
constexpr int MOST_FOR_EACH = 20;     // cars, and people, as in the original
constexpr int MOST_FOR_ALL = 300;     // of many players each has fewer around: free cars take time
constexpr float AT_JUNCTION = 15;     // metres from the end of a road

// Those that others come and go around. If nobody plays, all riders.
std::vector<Vec2f> playerPlaces(const World& world) {
    std::vector<Vec2f> players, others;
    for (const auto [id, rider] : world.riders) {
        (isSomebodys(rider) ? players : others).push_back(RR_vec3ToVec2(rider.body.body.pos));
    }
    return players.empty() ? others : players;
}

// Whether any of these vehicles or people is within that many metres.
template <typename Things>
bool isAnyWithin(const Things& things, const Vec2f& place, float dist) {
    for (const auto [id, thing] : things) {
        if (RR_vec2DistanceSq(RR_vec3ToVec2(thing.body.pos), place) < dist * dist) {
            return true;
        }
    }
    return false;
}

bool isNearAny(const std::vector<Vec2f>& places, const Vec2f& place, float dist) {
    return std::ranges::any_of(places, [&](const Vec2f& other) { return RR_vec2DistanceSq(other, place) < dist * dist; });
}

bool isStep(const World& world, std::uint32_t number, float per_second) {
    const auto every = std::max(static_cast<std::uint32_t>(static_cast<float>(world.rules.steps_per_second) / per_second), 1U);
    return (world.step + number) % every == 0;
}

struct RoadPoint {
    MapPlace place;
    Vec2f middle;
};

// The roads around one player.
class Surroundings {
public:
    Surroundings(const RoadMap& roads, const Vec2f& middle) : m_roads(roads), m_middle(middle) {
        for (int i = 0; i < roads.curveCount(); i++) {
            const RoadCurve& curve = roads.curve(i);
            if (roads.roadLength(curve.road) > 2 * AT_JUNCTION && RR_vec2DistanceSq(RR_bezier2Point(curve.shape, 0.5f), middle) < REACH * REACH) {
                m_curves.push_back(i);
                m_length += curve.length;
            }
        }
    }

    int wanted(float per_km, int most) const { return std::min(wholePart(m_length * 0.001f * per_km + 0.5f), most); }
    bool has(const Vec3f& place) const { return RR_vec2DistanceSq(RR_vec3ToVec2(place), m_middle) < REACH * REACH; }

    // Any place on them, every metre with the same chance. Nothing if that one is at a junction.
    std::optional<RoadPoint> anyPoint(Random& random) const {
        float left = RR_randF(random, m_length);
        for (const int number : m_curves) {
            const RoadCurve& curve = m_roads.curve(number);
            if (left > curve.length) {
                left -= curve.length;
                continue;
            }
            const MapPlace place = {number, left / curve.length};
            const float dist = m_roads.distOf(place);
            if (dist < AT_JUNCTION || dist > m_roads.roadLength(curve.road) - AT_JUNCTION) {
                break;
            }
            return RoadPoint{place, m_roads.middleAt(place)};
        }
        return std::nullopt;
    }

private:
    const RoadMap& m_roads;
    Vec2f m_middle;
    std::vector<int> m_curves;
    float m_length = 0;
};

class Spawner {
public:
    Spawner(Ride& ride, const RoadMap& roads)
        : m_ride(ride), m_world(ride.world), m_roads(roads), m_players(playerPlaces(ride.world)),
          m_most(RR_clampI(MOST_FOR_ALL / std::max(static_cast<int>(m_players.size()), 1), 2, MOST_FOR_EACH)) {}

    std::size_t playerCount() const { return m_players.size(); }

    // As many as there should be around that player, but no more than `most` now.
    void fill(std::size_t player, int most, float nearest_car, float nearest_person) {
        const Surroundings around(m_roads, m_players[player]);
        int cars = around.wanted(m_world.rules.vehicles_per_km, m_most);
        for (const auto [id, car] : m_world.vehicles) {
            cars -= car.is_roaming && around.has(car.body.pos) ? 1 : 0;
        }
        for (int i = 0; i < std::min(cars, most); i++) {
            tryOften([&] { return addCar(around, nearest_car); });
        }
        int people = around.wanted(m_world.rules.people_per_km, m_most);
        for (const auto [id, person] : m_world.people) {
            people -= !person.is_kept && around.has(person.body.pos) ? 1 : 0;
        }
        for (int i = 0; i < std::min(people, most); i++) {
            tryOften([&] { return addPedestrian(around, nearest_person); });
        }
    }

private:
    template <typename Try>
    static void tryOften(const Try& add) {
        constexpr int TRIES = 6;
        for (int i = 0; i < TRIES && !add(); i++) {
        }
    }

    bool addCar(const Surroundings& around, float nearest) {
        constexpr float ROOM = 40;  // metres to the next one
        const std::optional<RoadPoint> point = around.anyPoint(m_world.random);
        const bool is_against = RR_randI(m_world.random, 2) == 1;
        if (!point || isNearAny(m_players, point->middle, nearest) || isBlocked(point->place)) {
            return false;
        }
        const Vec2f along = m_roads.alongAt(point->place, is_against);
        const Vec2f place = beside(point->middle, along, m_roads.sidesAt(point->place, is_against).lane);
        const std::optional<float> height = onlyRoadHeight(m_ride.ground, place);
        if (!height || isAnyWithin(m_world.vehicles, place, ROOM)) {
            return false;
        }
        addRoamingVehicle(m_ride, {place.x, place.y, *height}, along);
        return true;
    }

    // Something stands on the road, so that a car couldn't begin there.
    bool isBlocked(const MapPlace& place) const {
        constexpr float ROOM = 10;  // metres
        const float room = ROOM / m_roads.curve(place.curve).length;
        return std::ranges::any_of(m_roads.blocks(place.curve), [&](const RoadBlock& block) { return block.is_on_road && place.t > block.from - room && place.t < block.to + room; });
    }

    // At the edge of the road, on either side, as RR_propPlace has them.
    bool addPedestrian(const Surroundings& around, float nearest) {
        constexpr float ROOM = 5;
        const std::optional<RoadPoint> point = around.anyPoint(m_world.random);
        const bool is_left = RR_randI(m_world.random, 2) == 1;
        if (!point || isNearAny(m_players, point->middle, nearest)) {
            return false;
        }
        const Vec2f along = m_roads.alongAt(point->place, is_left);
        const RoadSides sides = m_roads.sidesAt(point->place, is_left);
        const Vec2f place = beside(point->middle, along, sides.right + RR_minF(0.5f, sides.right_side * 0.5f));
        const std::optional<float> road_height = onlyRoadHeight(m_ride.ground, point->middle);
        const std::optional<float> height = road_height ? nearestHeight(m_ride.ground, place, *road_height) : std::nullopt;
        if (!height || std::fabs(*height - *road_height) > SAME_HEIGHT || isAnyWithin(m_world.people, place, ROOM)) {
            return false;
        }
        addRoamingPerson(m_world, {place.x, place.y, *height}, RR_atan2Fast(along.y, along.x));
        return true;
    }

    Ride& m_ride;
    World& m_world;
    const RoadMap& m_roads;
    std::vector<Vec2f> m_players;
    int m_most;  // for each player
};

// Those that somebody has taken come back one by one, unseen.
void returnPickups(Ride& ride) {
    World& world = ride.world;
    const std::vector<PickupPlace>& all = ride.ground.map.pickup_places;
    if (all.empty() || !isStep(world, 0, 1)) {
        return;
    }
    const PickupPlace& place = all[world.step / static_cast<std::uint32_t>(world.rules.steps_per_second) % all.size()];
    const auto is_it = [&](const PickupPlace& other) { return other.kind == place.kind && RR_vec3Distance(other.position, place.position) < SAME_HEIGHT; };
    if (isPickupUseful(world, place.kind) && !isNearAny(playerPlaces(world), RR_vec3ToVec2(place.position), NEAREST) && std::ranges::none_of(world.race.pickups, is_it)) {
        world.race.pickups.push_back(place);
    }
}

}  // namespace

void fillRoads(Ride& ride) {
    if (const RoadMap* const roads = roadsOf(ride.world)) {
        Spawner spawner(ride, *roads);
        for (std::size_t i = 0; i < spawner.playerCount(); i++) {
            spawner.fill(i, MOST_FOR_EACH, NEAREST_FIRST, NEAREST_FIRST_PERSON);
        }
    }
}

void spawnRoaming(Ride& ride) {
    const RoadMap* const roads = roadsOf(ride.world);
    if (roads == nullptr) {
        return;
    }
    Spawner spawner(ride, *roads);
    for (std::size_t i = 0; i < spawner.playerCount(); i++) {
        if (isStep(ride.world, static_cast<std::uint32_t>(i) * 5, CHECKS_PER_SECOND)) {
            spawner.fill(i, 1, NEAREST, NEAREST);
        }
    }
    returnPickups(ride);
}

void leaveFarRoaming(Ride& ride) {
    World& world = ride.world;
    const std::vector<Vec2f> players = playerPlaces(world);
    const auto is_far = [&](int number, const Vec3f& place, float dist) { return isStep(world, static_cast<std::uint32_t>(number), 1) && !isNearAny(players, RR_vec3ToVec2(place), dist); };
    for (const VehicleId id : std::vector(world.race.traffic)) {
        constexpr float STANDS = 0.5f;  // metres a second. Such a one makes room for another as soon as nobody sees it, so that no heap grows
        const Vehicle& car = *world.vehicles.find(id);
        const bool stays = car.is_kept || (car.is_free && !car.is_roaming);
        if (!stays && is_far(car.number, car.body.pos, car.body.speed < STANDS ? NEAREST : LEAVES)) {
            removeVehicle(world, id);
        }
    }
    for (const auto [id, person] : world.people) {
        if (!person.is_kept && is_far(person.number, person.body.pos, LEAVES)) {
            world.people.remove(id);
        }
    }
}

// --- The riders ---

void followNearestRoad(const Ride& ride, Rider& rider) {
    const RoadMap* const roads = roadsOf(ride.world);
    if (roads == nullptr) {
        return;
    }
    const Vec3f& pos = rider.machine.body.pos;
    const Vec2f front = {rider.machine.forward_axis.x, rider.machine.forward_axis.y};
    const MapPlace place = roads->nearest(RR_vec3ToVec2(pos), front);
    if (place.curve == NO_CURVE) {
        return;
    }
    // All who are on one road see it from the same side, so that they can be compared.
    const Vec2f along = roads->alongAt(place, false);
    const Vec2f to_left = {-along.y, along.x};
    PathPos& path = rider.path;
    path.normal = to_left;
    path.road_offset = -RR_vec2Dot(RR_vec2Sub(RR_vec3ToVec2(pos), roads->middleAt(place)), to_left);
    if (!rider.machine.tumbling) {
        // Which way they rode, for putBackOnNearestRoad().
        path.normal_ahead = RR_vec2Dot(front, along) < 0 ? Vec2f{-to_left.x, -to_left.y} : to_left;
    }
}

namespace {

// Goes along the roads, over any junction.
struct RoadWalk {
    const RoadMap& roads;
    MapPlace place;
    bool is_against = false;

    // False where the road ends.
    bool goOn(float metres) {
        while (true) {
            const float length = RR_maxF(roads.curve(place.curve).length, 0.1f);
            const float left = (is_against ? place.t : 1 - place.t) * length;
            if (metres <= left) {
                place.t += (is_against ? -metres : metres) / length;
                return true;
            }
            metres -= RR_maxF(left, 0.1f);
            if (const int next = roads.nextCurve(place.curve, is_against); next != NO_CURVE) {
                place = {next, is_against ? 1.0f : 0.0f};
                continue;
            }
            const std::span<const RoadExit> exits = roads.exits(RoadMap::endAhead(roads.curve(place.curve).road, is_against));
            const auto exit = std::ranges::find(exits, false, &RoadExit::is_sharp);
            if (exit == exits.end()) {
                return false;
            }
            place = roads.placeAt(exit->end);
            is_against = RoadMap::isAgainst(exit->end);
        }
    }
};

constexpr float PUT_BACK_SPEED = 6.8f;  // metres a second: the original's slowest

bool isLaneFree(const Ride& ride, RiderId self, const RoadWalk& at, const Vec3f& place, const Vec2f& along, float lane) {
    constexpr float RIDER_ROOM = 3, CAR_ROOM = 5;  // metres
    constexpr float OTHER_LEVEL = 5;
    const World& world = ride.world;
    const auto is_near = [&](const Vec3f& pos, const Vec3f& vel, float room) {
        return std::fabs(pos.z - place.z) < OTHER_LEVEL && std::ranges::any_of(std::array{0.0f, 0.5f, 1.0f}, [&](float seconds) {
            const Vec2f to = {pos.x + (vel.x - along.x * PUT_BACK_SPEED) * seconds - place.x, pos.y + (vel.y - along.y * PUT_BACK_SPEED) * seconds - place.y};
            return RR_vec2Dot(to, to) < room * room;
        });
    };
    for (const auto [id, car] : world.vehicles) {
        if (is_near(car.body.pos_next, car.body.vel_next, CAR_ROOM + car.length * 0.5f)) {
            return false;
        }
    }
    for (const auto [id, other] : world.riders) {
        if (id != self && other.is_active && is_near(other.machine.body.pos, {}, RIDER_ROOM)) {
            return false;
        }
    }
    const float side = at.is_against ? -lane : lane;
    const float room = RIDER_ROOM / at.roads.curve(at.place.curve).length;
    return std::ranges::none_of(at.roads.blocks(at.place.curve), [&](const RoadBlock& block) {
        return at.place.t > block.from - room && at.place.t < block.to + room && side > block.left - 1 && side < block.right + 1 && block.top > place.z + 0.3f && block.bottom < place.z + 2;
    });
}

}  // namespace

std::optional<RoamPlace> freeLaneNear(const Ride& ride, RiderId rider, const Vec3f& pos, const Vec2f& way) {
    constexpr float STEP = 5, FARTHEST = 150;  // metres
    const RoadMap* const roads = roadsOf(ride.world);
    const MapPlace nearest = roads != nullptr ? roads->nearest(RR_vec3ToVec2(pos), way) : MapPlace();
    if (nearest.curve == NO_CURVE) {
        return std::nullopt;
    }
    const bool is_against = RR_vec2Dot(roads->alongAt(nearest, false), way) < 0;
    RoadWalk ahead = {*roads, nearest, is_against};
    RoadWalk back = {*roads, nearest, !is_against};
    const auto look = [&](const RoadWalk& at, bool looks_back, bool only_road) -> std::optional<RoamPlace> {
        const bool is_other_way = at.is_against != looks_back;
        const Vec2f along = roads->alongAt(at.place, is_other_way);
        const float lane = roads->sidesAt(at.place, is_other_way).lane;
        const Vec2f place = beside(roads->middleAt(at.place), along, lane);
        const std::optional<float> height = nearestHeight(ride.ground, place, pos.z, only_road);
        if (!height || !isLaneFree(ride, rider, {*roads, at.place, is_other_way}, {place.x, place.y, *height}, along, lane)) {
            return std::nullopt;
        }
        return RoamPlace{{place.x, place.y, *height}, RR_angleWrap(RR_atan2Fast(along.y, along.x))};
    };
    bool goes_ahead = true, goes_back = true;
    for (float away = 0; away <= FARTHEST && (goes_ahead || goes_back); away += STEP) {
        if (goes_ahead) {
            if (const std::optional<RoamPlace> found = look(ahead, false, true)) {
                return found;
            }
        }
        if (goes_back && away > 0) {
            if (const std::optional<RoamPlace> found = look(back, true, true)) {
                return found;
            }
        }
        goes_ahead = goes_ahead && ahead.goOn(STEP);
        goes_back = goes_back && back.goOn(STEP);
    }
    // Some roads are only on the map: there is water or a meadow. Then on the nearest one that is really there.
    std::vector<std::pair<float, int>> others;
    for (int curve = 0; curve < roads->curveCount(); curve++) {
        others.push_back({RR_vec2DistanceSq(roads->middleAt({curve, 0.5f}), RR_vec3ToVec2(pos)), curve});
    }
    std::ranges::sort(others);
    for (const bool only_road : {true, false}) {
        for (const auto& [dist, curve] : others) {
            const MapPlace middle = {curve, 0.5f};
            if (const std::optional<RoamPlace> found = look({*roads, middle, RR_vec2Dot(roads->alongAt(middle, false), way) < 0}, false, only_road)) {
                return found;
            }
        }
    }
    return std::nullopt;
}

bool putBackOnNearestRoad(Ride& ride, Rider& rider) {
    constexpr float SEARCH_ABOVE = 1;
    World& world = ride.world;
    Bike& bike = rider.machine;
    const BikeKind* const kind = world.content.bikes.find(rider.bike);
    if (!world.race.can_put_back || kind == nullptr || isSeated(rider)) {
        return false;
    }
    const Vec2f way = toRight(rider.path.normal_ahead);
    std::optional<RoamPlace> place = freeLaneNear(ride, bike.racer, bike.body.pos, way);
    if (!place) {
        // A world without a road that is any good: to the start.
        const GridPlace grid = gridPlace(ride.path, 0);
        place = {{grid.place.x, grid.place.y, nearestHeight(ride.ground, grid.place, LOWEST_GROUND).value_or(0)}, grid.heading};
    }
    world.race.can_put_back = false;
    // Nobody is out for good here, also if the police or a mod had them.
    rider.info.racing = rider.info.racing || rider.info.busted || rider.info.wrecked;
    rider.info.busted = rider.info.wrecked = false;
    rider.is_out = false;
    RR_riderReset(rider.body);
    RR_bikeReset(ride, bike, *kind);
    RR_bikePlace(ride, bike, RR_vec3ToVec2(place->pos), place->heading, PUT_BACK_SPEED, place->pos.z + SEARCH_ABOVE);
    RR_bikeRiderGetOn(ride, rider);
    if (rider.control == RiderControl::COMPUTER) {
        CpuRider self(ride, rider);
        RR_cpuReset(self);
    }
    RR_racerPathReset(rider);
    followNearestRoad(ride, rider);
    // The camera has to jump with him.
    ride.send({.kind = RideEventKind::PUT_BACK, .rider = bike.racer, .place = bike.body.pos, .velocity = bike.body.vel});
    return true;
}
