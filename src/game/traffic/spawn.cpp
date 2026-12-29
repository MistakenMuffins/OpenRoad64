#include "game/traffic/spawn.hpp"

#include <algorithm>
#include <cmath>

#include "game/cars/beside_road.hpp"
#include "game/cars/car_driver.hpp"
#include "game/cars/free_cars.hpp"
#include "game/core/angles.hpp"
#include "game/core/float_mode.hpp"
#include "game/core/numbers.hpp"
#include "game/race/near_cells.hpp"
#include "game/race/racer_info.hpp"
#include "game/race/rules.hpp"
#include "game/race/spawn_plan.hpp"
#include "game/traffic/traffic.hpp"

namespace {

// In Content::vehicles.
constexpr int POLICE_CAR = 29;
constexpr int AMBULANCE = 31, HOT_DOG_TRUCK = 32;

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
    car.speed_scale = model.speed_scale;
}

// First come the original's, then those of mods. False if there is no such number.
bool setModel(Vehicle& car, const Content& content, int number) {
    const int own = static_cast<int>(content.vehicles.size());
    if (number < 0 || number >= vehicleKindCount(content)) {
        return false;
    }
    if (number < own) {
        setModel(car, content.vehicles[static_cast<std::size_t>(number)]);
        return true;
    }
    const AddedVehicle& kind = content.added_vehicles[static_cast<std::uint32_t>(number - own)].value;
    setModel(car, kind.like);
    car.added = number - own;
    car.mass = kind.mass;
    return true;
}

// RR_instAddTraffic.
int pickModel(const World& world, Random& random) {
    int model = RR_randI(random, static_cast<int>(world.content.vehicles.size()));
    // ORIGINAL BUG: this is meant to leave out the police car, but asks before the number is one of an object.
    if (model == POLICE_CAR && !world.bugs.has(OriginalBug::POLICE_CARS_JUST_DRIVE)) {
        model = POLICE_CAR - 1 - RR_randI(random, 6);
    }
    // ORIGINAL BUG: what it takes for ambulances are two numbers, and the second one is the hot dog truck's.
    if (model == HOT_DOG_TRUCK && world.bugs.has(OriginalBug::NO_HOT_DOG_TRUCK)) {
        model = AMBULANCE;
    }
    return model;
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
    car.offset = car.dir * LANE_OFFSET;
    car.level_side = {-dir.y, dir.x, 0};
    body.axes = {.x = {dir.x, dir.y, 0}, .y = car.level_side, .z = car.ground_normal};
    body.axes_next = body.axes;
    body.euler = {0, 0, RR_angleWrap(RR_atan2Fast(dir.y, dir.x))};
    body.euler_next = body.euler;
    body.quat = RR_eulerToQuat(body.euler);
    body.quat_next = body.quat;
    car.accel = gravity;
}

}  // namespace

void placeOnPath(Vehicle& car, const TrackPath& path, const TrackSpot& spot, float gravity) {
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

namespace {

// Files it behind all others, until the next step sorts them.
VehicleId enter(World& world, Vehicle& car) {
    std::vector<VehicleId>& order = world.race.traffic;
    car.order = static_cast<int>(order.size());
    const VehicleId id = putNumbered(world.vehicles, car);
    order.push_back(id);
    return id;
}

// The original has room for 20. A race with lots of vehicles gets there now and then, and the next ones don't come. Here the
// same for each player.
int mostVehicles(const World& world) { return 20 * std::max(playerCount(world), 1); }

int spawnedVehicles(const World& world) {
    return static_cast<int>(std::ranges::count_if(world.race.traffic, [&](VehicleId id) {
        const Vehicle& car = *world.vehicles.find(id);
        return !car.is_kept && !car.is_free;
    }));
}

}  // namespace

std::optional<TrackSpot> RR_roadSpotFind(const TrackPath& path, float dist) {
    RacerInfo start;
    RR_racerInfoReset(path, start);
    TrackSpot spot;
    RR_racerInfoPlaceAt(path, dist, start, spot.node, spot.t);
    const auto node_at = [&](int ahead) -> const PathNode& { return path.nodes[static_cast<std::size_t>(spot.node + ahead)]; };
    const bool is_at_junction = node_at(2).type != RoadNodeType::POINT && node_at(0).type != RoadNodeType::POINT;
    if (is_at_junction || (node_at(1).flags & RoadNode::NO_PLACING) != 0) {
        return std::nullopt;
    }
    return spot;
}

namespace {

Vehicle newVehicle(const World& world, Random& random, int number, bool is_police) {
    Vehicle car;
    car.number = number;
    car.chase_time = is_police ? world.rules.police.car_chase_seconds : 0;
    car.body.params = vehicleBody();
    if (RR_randI(random, 100) < 30) {
        const float dist = RR_randF(random, 100);
        car.pass_dist_sq = dist * dist;
    }
    setModel(car, world.content.vehicles[static_cast<std::size_t>(is_police ? POLICE_CAR : pickModel(world, random))]);
    return car;
}

void place(const World& world, const TrackPath& path, Random& random, Vehicle& car, const TrackSpot& spot) {
    car.dir = car.kind != VehicleKind::POLICE_CAR && RR_randI(random, 100) < 50 ? -1.0f : 1.0f;
    placeOnPath(car, path, spot, world.content.ride_tuning.gravity);
}

constexpr float FINISH_GAP = 100;       // metres before the end of the path: none comes there
constexpr float FREE_CAR_ROOM = 12;     // metres to a free car, which may stand anywhere
constexpr float AHEAD = 350;            // so far before the leading player they come

}  // namespace

Vehicle RR_trafficInit(Ride& ride, int number, bool is_police) { return newVehicle(ride.world, ride.world.random, number, is_police); }

void RR_trafficPlace(Ride& ride, Vehicle& car, const TrackSpot& spot) { place(ride.world, ride.path, ride.world.random, car, spot); }

void RR_trafficSpawn(Ride& ride, float dist, int& police_cars) {
    World& world = ride.world;
    if (dist > ride.path.path_length - FINISH_GAP || spawnedVehicles(world) >= mostVehicles(world) || world.content.vehicles.size() <= POLICE_CAR) {
        return;
    }
    const std::optional<TrackSpot> spot = RR_roadSpotFind(ride.path, dist);
    if (!spot || isFreeCarOn(world, ride.path, {.dist = dist, .half_length = FREE_CAR_ROOM})) {
        return;
    }
    const bool is_police = RR_rand01(world.random) < world.race.police_car_share;
    if (is_police && police_cars >= world.rules.police.most_cars) {
        return;
    }
    Vehicle car = RR_trafficInit(ride, world.race.vehicles_spawned++, is_police);
    RR_trafficPlace(ride, car, *spot);
    enter(world, car);
    // ORIGINAL BUG: it counts each vehicle as a police car, until the next step counts them again. Without a switch, as
    // it takes several in one step to make a difference.
    police_cars++;
}

VehicleId addRoamingVehicle(Ride& ride, const Vec3f& pos, const Vec2f& along) {
    World& world = ride.world;
    if (world.content.vehicles.size() <= POLICE_CAR) {
        return {};
    }
    Vehicle car = RR_trafficInit(ride, world.race.vehicles_spawned++, false);
    RR_trafficPlaceAt(car, RR_vec3ToVec2(pos), along, ride.tuning().gravity);
    car.body.pos.z = car.body.pos_next.z = pos.z;
    car.is_free = true;
    car.is_roaming = true;
    car.state.motion.needs_ground = true;
    findPlaceOnPath(world, car);
    giveTask(world, car, CarTask::DRIVE);
    return enter(world, car);
}

float policeCarShare(const RaceRules& rules) {
    const float police = rules.police.per_km * rules.police.car_share;
    return police > 0 ? police / (rules.vehicles_per_km + police) : 0;
}

namespace {

SpawnPlan spreadVehicles(const RaceRules& rules, float path_length, Random& random) {
    return spreadOver(path_length, static_cast<unsigned>(wholePart(path_length * 0.001f * (rules.vehicles_per_km + rules.police.per_km))), 400, 200, random);
}

}  // namespace

void planTraffic(Ride& ride) {
    RaceState& race = ride.world.race;
    race.vehicle_plan = spreadVehicles(ride.world.rules, ride.path.path_length, vehicleRandom(ride.world));
    if (race.vehicle_plan.step > 0) {
        race.police_car_share = policeCarShare(ride.world.rules);
    }
}

Random& vehicleRandom(World& world) { return world.rules.has_planned_vehicles ? world.race.vehicle_random : world.random; }

// --- Planned from the beginning ---

namespace {

// Each vehicle has numbers of its own, so that it stays the same whatever becomes of the others.
Random numbersOfNext(Random& random) {
    std::uint32_t mixed = RR_randNext(random);
    for (int i = 0; i < 2; i++) {
        mixed = (mixed ^ (mixed >> 16)) * 0x45D9F3Bu;
    }
    return {mixed ^ (mixed >> 16)};
}

// It comes as it has stood there: down on the ground and tilted like it, for which it else takes its first steps.
void settle(const Ground& ground, Vehicle& car) {
    constexpr int STEPS = 30;
    Body& body = car.body;
    for (int i = 0; i < STEPS && (i == 0 || !car.off_world); i++) {
        RR_trafficFollowGround(ground, car);
        body.pos = body.pos_next;
        body.euler = body.euler_next;
        body.quat = body.quat_next;
        body.axes = body.axes_next;
        car.level_side = {body.axes.y.x, body.axes.y.y, 0};
        RR_vec3Normalize(car.level_side);
    }
}

// None where nothing may stand.
std::optional<Vehicle> vehicleAt(const World& world, const TrackPath& path, const Ground& ground, float dist, float police_share, Random random) {
    const std::optional<TrackSpot> spot = dist > path.path_length - FINISH_GAP ? std::nullopt : RR_roadSpotFind(path, dist);
    if (!spot || world.content.vehicles.size() <= POLICE_CAR) {
        return std::nullopt;
    }
    const bool is_police = RR_rand01(random) < police_share;
    Vehicle car = newVehicle(world, random, 0, is_police);
    place(world, path, random, car, *spot);
    settle(ground, car);
    return car.off_world ? std::nullopt : std::optional(car);
}

// As RR_trafficSpawn for each that is due, but exactly at its place. If the leader is suddenly much further on, none comes behind him.
void spawnPlanned(Ride& ride, float leader_dist, int police_cars) {
    constexpr int MOST_AT_ONCE = 1000;  // the next step goes on
    World& world = ride.world;
    RaceState& race = world.race;
    for (int i = 0; i < MOST_AT_ONCE && race.vehicle_plan.next < leader_dist; i++) {
        const float dist = race.vehicle_plan.next + AHEAD;
        race.vehicle_plan.next += race.vehicle_plan.step;
        const Random random = numbersOfNext(race.vehicle_random);
        if (dist < leader_dist || spawnedVehicles(world) >= mostVehicles(world) || isFreeCarOn(world, ride.path, {.dist = dist, .half_length = FREE_CAR_ROOM})) {
            continue;
        }
        std::optional<Vehicle> car = vehicleAt(world, ride.path, ride.ground, dist, race.police_car_share, random);
        const bool is_police = car && car->chase_time > 0;
        if (!car || (is_police && police_cars >= world.rules.police.most_cars)) {
            continue;
        }
        car->number = race.vehicles_spawned++;
        enter(world, *car);
        police_cars += is_police ? 1 : 0;
    }
}

}  // namespace

VehiclePlan vehiclePlan(const World& world, const TrackPath& path) {
    const RaceState& race = world.race;
    // In a free roam they come around each player instead, wherever he is.
    if (!world.rules.has_planned_vehicles || !race.is_set_up || modeRules(world).roams) {
        return {};
    }
    if (race.phase != RacePhase::COUNTDOWN) {
        return {race.vehicle_plan, race.vehicle_random.seed, race.police_car_share};
    }
    const ConsoleFloats float_mode;
    Random random = race.vehicle_random;
    const SpawnPlan places = spreadVehicles(world.rules, path.path_length, random);  // as planTraffic() at the end of the countdown
    return {places, random.seed, policeCarShare(world.rules)};
}

std::vector<PlannedVehicle> plannedVehicles(const World& world, const TrackPath& path, const WorldMap& map) {
    const ConsoleFloats float_mode;
    const Ground ground = {map, world.content.ride_tuning.surfaces};
    std::vector<PlannedVehicle> planned;
    VehiclePlan plan = vehiclePlan(world, path);
    while (planned.size() < MAX_ON_ROAD && plan.places.next + AHEAD <= path.path_length - FINISH_GAP) {
        PlannedVehicle& next = planned.emplace_back(plan);
        Random random = {plan.seed};
        next.car = vehicleAt(world, path, ground, plan.places.next + AHEAD, plan.police_share, numbersOfNext(random));
        plan.seed = random.seed;
        plan.places.next += plan.places.step;
    }
    return planned;
}

void spawnTraffic(Ride& ride, float leader_dist) {
    const World& world = ride.world;
    // Of the free ones only those that chase take the place of another one.
    int police_cars = static_cast<int>(std::ranges::count_if(world.race.traffic, [&](VehicleId id) {
        const Vehicle& car = *world.vehicles.find(id);
        return car.kind == VehicleKind::POLICE_CAR && (!car.is_free || car.chase == CarChase::CHOSEN);
    }));
    if (world.rules.has_planned_vehicles) {
        spawnPlanned(ride, leader_dist, police_cars);
        return;
    }
    RR_eventRepeat(ride.world.race.vehicle_plan, leader_dist, [&] { RR_trafficSpawn(ride, AHEAD + leader_dist, police_cars); });
}

int vehicleKindCount(const Content& content) { return static_cast<int>(content.vehicles.size() + content.added_vehicles.size()); }

VehicleId addVehicle(World& world, const TrackPath& path, int model, float dist, float dir) {
    Vehicle car;
    if (path.nodes.empty() || !setModel(car, world.content, model)) {
        return {};
    }
    car.number = world.race.vehicles_spawned++;
    car.is_kept = true;
    car.body.params = vehicleBody();
    car.dir = dir < 0 ? -1.0f : 1.0f;
    RacerInfo start;
    RR_racerInfoReset(path, start);
    TrackSpot spot;
    RR_racerInfoPlaceAt(path, dist, start, spot.node, spot.t);
    placeOnPath(car, path, spot, world.content.ride_tuning.gravity);
    return enter(world, car);
}

VehicleId addVehicleAt(World& world, int model, const Vec3f& pos, float heading) {
    Vehicle car;
    if (!setModel(car, world.content, model)) {
        return {};
    }
    car.number = world.race.vehicles_spawned++;
    car.body.params = vehicleBody();
    RR_trafficPlaceAt(car, RR_vec3ToVec2(pos), {consoleCos(heading), consoleSin(heading)}, world.content.ride_tuning.gravity);
    Body& body = car.body;
    body.pos.z = body.pos_next.z = pos.z;
    body.vel = body.vel_next = {};
    body.speed = body.speed_next = 0;
    return enter(world, car);
}

void removeVehicle(World& world, VehicleId id) {
    if (world.vehicles.remove(id)) {
        RR_trafficSort(world);
    }
}

void leaveFarTraffic(Ride& ride) {
    if (ride.path.nodes.empty() || ride.world.vehicles.empty() || modeRules(ride.world).roams) {
        return;  // leaveFarRoaming()
    }
    const NearCells near(ride.world, ride.path, ride.ground.map);
    const std::vector<VehicleId> traffic = ride.world.race.traffic;
    for (const VehicleId id : traffic) {
        const Vehicle& vehicle = *ride.world.vehicles.find(id);
        const bool stays = vehicle.is_kept || (vehicle.is_free && !comesBack(vehicle));
        if (!stays && !near.has(vehicle.body.pos_next)) {
            removeVehicle(ride.world, id);
        }
    }
}
