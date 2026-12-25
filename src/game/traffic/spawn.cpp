#include "game/traffic/spawn.hpp"

#include <algorithm>
#include <cmath>

#include "game/core/angles.hpp"
#include "game/core/numbers.hpp"
#include "game/race/racer_info.hpp"
#include "game/race/rules.hpp"
#include "game/race/spawn_plan.hpp"
#include "game/traffic/traffic.hpp"

namespace {

constexpr int POLICE_CAR = 29;  // in Content::vehicles

// RR_trafficBodyInit: 2 tons, without spheres.
BodyParams vehicleBody() {
    BodyParams params;
    params.mass = 2000;
    params.radius = 1;
    params.max_radius = 4;
    params.inertia = {1400, 1400, 1400};
    params.inv_inertia = {0.0007142857f, 0.0007142857f, 0.0007142857f};
    params.friction_kind = FrictionKind::MACHINE;
    params.drag_scale = 5;
    params.sphere_count = 0;
    return params;
}

void setModel(Vehicle& car, const VehicleModel& model) {
    car.object_kind = model.object_kind;
    car.kind = model.kind;
    car.height = model.height;
    car.width = model.width;
    car.length = model.length;
    car.wheelbase = model.length * 0.666f;
}

// RR_instAddTraffic.
int pickModel(Ride& ride) {
    Random& random = ride.world.random;
    int model = RR_randI(random, static_cast<int>(ride.world.content.vehicles.size()));
    // ORIGINAL BUG: this is meant to leave out the police car, but asks before the number is one of an object.
    if (model == POLICE_CAR && !ride.has(OriginalBug::POLICE_CARS_JUST_DRIVE)) {
        model = POLICE_CAR - 1 - RR_randI(random, 6);
    }
    return model;
}

// The slot of an ID counts for nothing in the race, but every PC has to give the same one, also a PC that joined later:
// so the first free slot, and as the generation the vehicle's number, which never comes again.
VehicleId insert(World& world, const Vehicle& car) {
    std::uint32_t slot = 0;
    while (world.vehicles.idAt(slot)) {
        slot++;
    }
    const VehicleId id = {slot, static_cast<std::uint32_t>(car.number) + 1};
    world.vehicles.put(id, car);
    return id;
}

// RR_trafficPlaceAt: at that place, driving along `dir`, which is 1 long. Its height only comes with the ground.
void RR_trafficPlaceAt(Vehicle& car, const Vec2f& pos, const Vec2f& dir, float gravity) {
    constexpr float SPEED = 30;
    Body& body = car.body;
    car.mode = DriveMode::LANE;
    car.new_mode = DriveMode::LANE;
    body.speed = SPEED;
    body.speed_next = SPEED;
    body.vel = {dir.x * SPEED, dir.y * SPEED, 0};
    body.vel_next = body.vel;
    body.pos = {pos.x, pos.y, 0};
    body.pos_next = body.pos;
    car.lane_side = car.dir;
    car.offset = car.dir * 2.75f;
    car.level_side = {-dir.y, dir.x, 0};
    body.axes = {.x = {dir.x, dir.y, 0}, .y = car.level_side, .z = car.ground_normal};
    body.axes_next = body.axes;
    body.euler = {0, 0, RR_angleWrap(RR_atan2Fast(dir.y, dir.x))};
    body.euler_next = body.euler;
    body.quat = RR_eulerToQuat(body.euler);
    body.quat_next = body.quat;
    car.accel = gravity;
}

void placeOnPath(Vehicle& car, const TrackPath& path, const RoadSpot& spot, float gravity) {
    constexpr float LANE_OFFSET = 2.75f;  // from the middle of the road to the middle of a lane
    RacerInfo place;
    RR_racerInfoReset(path, place);
    RR_racerInfoAdvance(path, place, spot.node, spot.t);
    const Bezier2 curve = path.nodeCurve(spot.node);
    Vec2f pos = RR_bezier2Point(curve, spot.t);
    Vec2f tangent = RR_bezier2Tangent(curve, spot.t);
    const Vec2f normal = RR_bezier2Normal(curve, spot.t);
    car.node = place.node;
    car.t = place.t;
    car.node_length = place.node_length;
    car.node_dist = place.node_dist;
    car.dist = place.node_dist + place.t * place.node_length;
    if (car.dir < 0) {
        tangent = {-tangent.x, -tangent.y};
    }
    pos.x -= normal.x * LANE_OFFSET * car.dir;
    pos.y -= normal.y * LANE_OFFSET * car.dir;
    RR_trafficPlaceAt(car, pos, tangent, gravity);
}

// Files it behind all others, until the next step sorts them.
VehicleId enter(World& world, Vehicle& car) {
    std::vector<VehicleId>& order = world.race.traffic;
    car.order = static_cast<int>(order.size());
    const VehicleId id = insert(world, car);
    order.push_back(id);
    return id;
}

// The original has room for 20. A race with lots of vehicles gets there now and then, and the next ones don't come. Here the
// same for each player.
int mostVehicles(const World& world) { return 20 * std::max(playerCount(world), 1); }

int spawnedVehicles(const World& world) {
    return static_cast<int>(std::ranges::count_if(world.race.traffic, [&](VehicleId id) { return !world.vehicles.find(id)->is_kept; }));
}

}  // namespace

std::optional<RoadSpot> RR_roadSpotFind(const TrackPath& path, float dist) {
    RacerInfo start;
    RR_racerInfoReset(path, start);
    RoadSpot spot;
    RR_racerInfoPlaceAt(path, dist, start, spot.node, spot.t);
    const auto node_at = [&](int ahead) -> const PathNode& { return path.nodes[static_cast<std::size_t>(spot.node + ahead)]; };
    const bool is_at_junction = node_at(2).type != RoadNodeType::POINT && node_at(0).type != RoadNodeType::POINT;
    if (is_at_junction || (node_at(1).flags & RoadNode::NO_PLACING) != 0) {
        return std::nullopt;
    }
    return spot;
}

Vehicle RR_trafficInit(Ride& ride, int number, bool is_police) {
    constexpr float CHASE_TIME = 60;
    Random& random = ride.world.random;
    Vehicle car;
    car.number = number;
    car.chase_time = is_police ? CHASE_TIME : 0;
    car.body.params = vehicleBody();
    if (RR_randI(random, 100) < 30) {
        const float dist = RR_randF(random, 100);
        car.pass_dist_sq = dist * dist;
    }
    setModel(car, ride.world.content.vehicles[static_cast<std::size_t>(is_police ? POLICE_CAR : pickModel(ride))]);
    return car;
}

void RR_trafficPlace(Ride& ride, Vehicle& car, const RoadSpot& spot) {
    car.dir = car.kind != VehicleKind::POLICE_CAR && RR_randI(ride.world.random, 100) < 50 ? -1.0f : 1.0f;
    placeOnPath(car, ride.path, spot, ride.tuning().gravity);
}

void RR_trafficSpawn(Ride& ride, float dist, int& police_cars) {
    constexpr float FINISH_GAP = 100;
    constexpr int MOST_POLICE_CARS = 3;
    World& world = ride.world;
    if (dist > ride.path.path_length - FINISH_GAP || spawnedVehicles(world) >= mostVehicles(world) || world.content.vehicles.size() <= POLICE_CAR) {
        return;
    }
    const std::optional<RoadSpot> spot = RR_roadSpotFind(ride.path, dist);
    if (!spot) {
        return;
    }
    const bool is_police = RR_rand01(world.random) < world.race.police_car_share;
    if (is_police && police_cars >= MOST_POLICE_CARS) {
        return;
    }
    Vehicle car = RR_trafficInit(ride, world.race.vehicles_spawned++, is_police);
    RR_trafficPlace(ride, car, *spot);
    enter(world, car);
    // ORIGINAL BUG: it counts each vehicle as a police car, until the next step counts them again. Without a switch, as
    // it takes several in one step to make a difference.
    police_cars++;
}

void planTraffic(Ride& ride) {
    const RaceRules& rules = ride.world.rules;
    RaceState& race = ride.world.race;
    const float length = ride.path.path_length;
    const auto count = static_cast<unsigned>(wholePart(length * 0.001f * (rules.vehicles_per_km + rules.police_per_km)));
    if (count != 0) {
        race.police_car_share = rules.police_per_km * 0.25f / (rules.vehicles_per_km + rules.police_per_km * 0.25f);
    }
    race.vehicle_plan = spreadOver(length, count, 400, 200, ride.world.random);
}

void spawnTraffic(Ride& ride, float leader_dist) {
    constexpr float AHEAD = 350;
    const World& world = ride.world;
    int police_cars = static_cast<int>(
        std::ranges::count_if(world.race.traffic, [&](VehicleId id) { return world.vehicles.find(id)->kind == VehicleKind::POLICE_CAR; }));
    RR_eventRepeat(ride.world.race.vehicle_plan, leader_dist, [&] { RR_trafficSpawn(ride, AHEAD + leader_dist, police_cars); });
}

VehicleId addVehicle(World& world, const TrackPath& path, int model, float dist, float dir) {
    const std::vector<VehicleModel>& models = world.content.vehicles;
    if (path.nodes.empty() || model < 0 || model >= static_cast<int>(models.size())) {
        return {};
    }
    Vehicle car;
    car.number = world.race.vehicles_spawned++;
    car.is_kept = true;
    car.body.params = vehicleBody();
    setModel(car, models[static_cast<std::size_t>(model)]);
    car.dir = dir < 0 ? -1.0f : 1.0f;
    RacerInfo start;
    RR_racerInfoReset(path, start);
    RoadSpot spot;
    RR_racerInfoPlaceAt(path, dist, start, spot.node, spot.t);
    placeOnPath(car, path, spot, world.content.ride_tuning.gravity);
    return enter(world, car);
}

void removeVehicle(World& world, VehicleId id) {
    if (world.vehicles.remove(id)) {
        RR_trafficSort(world);
    }
}

// --- Too far away ---

namespace {

// Which cells of the map are there for a player: from RR_worldUpdate in the decomp's src/world/world.c, for one view. It
// goes by where the camera looks; here by where the road goes, as every PC has to come to the same.
struct NearCells {
    int x = 0, y = 0;  // the player's
    int min_x = 0, max_x = 0, min_y = 0, max_y = 0;

    bool has(int cell_x, int cell_y) const {
        return x + min_x <= cell_x && cell_x <= x + max_x && y + min_y <= cell_y && cell_y <= y + max_y;
    }
};

struct Cell {
    int x = 0, y = 0;
};
Cell cellAt(const WorldMap& map, const Vec3f& place) {
    const auto half = static_cast<float>(map.width * map.cell_size >> 1);
    const auto number = [&](float at) { return wholePart((at * GROUND_UNITS_PER_METRE + half) / static_cast<float>(map.cell_size)); };
    return {number(place.x), number(place.y)};
}

NearCells nearCells(const Ride& ride, const Rider& player) {
    constexpr int AHEAD = 3;
    constexpr int BEHIND = 1;
    constexpr int BESIDE = 2;
    constexpr float SLANTED = 0.38268343f;  // the sine of 22.5 degrees
    const Vec2f way = RR_bezier2Tangent(ride.path.nodeCurve(player.info.node), RR_clampF(player.info.t, 0, 1));
    const Cell cell = cellAt(ride.ground.map, player.machine.body.pos);
    NearCells near{.x = cell.x, .y = cell.y};
    const bool is_slanted = std::fabs(way.x) > SLANTED && std::fabs(way.y) > SLANTED;
    const auto range = [&](float part, bool is_along, int& low, int& high) {
        const int ahead = is_slanted ? AHEAD - 1 : is_along ? AHEAD : BESIDE;
        const int behind = is_slanted || is_along ? BEHIND : BESIDE;
        low = part < 0 ? -ahead : -behind;
        high = part < 0 ? behind : ahead;
    };
    const bool is_along_x = std::fabs(way.x) > std::fabs(way.y);
    range(way.x, is_along_x, near.min_x, near.max_x);
    range(way.y, !is_along_x, near.min_y, near.max_y);
    return near;
}

}  // namespace

void leaveFarTraffic(Ride& ride) {
    if (ride.path.nodes.empty() || ride.world.vehicles.empty()) {
        return;
    }
    std::vector<NearCells> all;
    const bool has_players = playerCount(ride.world) > 0;  // without any, all riders count
    for (const auto [id, rider] : ride.world.riders) {
        if (rider.control == RiderControl::PLAYER || !has_players) {
            all.push_back(nearCells(ride, rider));
        }
    }
    const std::vector<VehicleId> traffic = ride.world.race.traffic;
    for (const VehicleId id : traffic) {
        const Vehicle& vehicle = *ride.world.vehicles.find(id);
        const Cell cell = cellAt(ride.ground.map, vehicle.body.pos_next);
        if (!vehicle.is_kept && std::ranges::none_of(all, [&](const NearCells& near) { return near.has(cell.x, cell.y); })) {
            removeVehicle(ride.world, id);
        }
    }
}
