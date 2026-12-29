#include "game/cars/free_cars.hpp"

#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>

#include "game/cars/beside_road.hpp"
#include "game/cars/car_driver.hpp"
#include "game/cars/car_physics.hpp"
#include "game/cars/room_ahead.hpp"
#include "game/race/rules.hpp"
#include "game/riders/way.hpp"
#include "game/things/seats.hpp"
#include "game/traffic/spawn.hpp"
#include "game/traffic/traffic.hpp"

namespace {

// Metres a second along its own front, below 0: backwards.
float ownSpeed(const Vehicle& car) { return RR_vec3Dot(car.body.vel, car.body.axes_next.x); }

// Whether it is where one of the traffic in that mode would be.
bool isPlaceFor(DriveMode mode, const PathNode& node, const Vehicle& car) {
    if (mode == DriveMode::OVERTAKE && !car.orders.has_offset) {
        const float room = car.width * 0.5f;
        return car.dir > 0 && car.offset > room - roadWidth(node.left_width) && car.offset < roadWidth(node.right_width) - room;
    }
    // Anywhere in that lane, if nothing of it is on the other side: the rest of the way it goes slowly to the side, as the others do where
    // a road gets wider.
    constexpr float NEAR_ENOUGH = 1;  // metres
    const float missing = std::fabs(car.offset - usualOffset(node, car, mode));
    const bool is_on_own_side = car.offset * car.dir > car.width * 0.5f;
    return missing < NEAR_ENOUGH || (is_on_own_side && !car.orders.has_offset && missing < laneWidth(node) * 0.5f);
}

// Whether it stands or drives along the road as one of the traffic would, so that nobody sees it change. Its driver may say that
// it is there: then it needn't be as exact, but it still mustn't turn or slide on the spot.
bool looksAlong(const TrackPath& path, const Vehicle& car, bool is_brought) {
    constexpr float STRAIGHT = 0.98f;         // the cosine of 11 degrees
    constexpr float NEARLY_STRAIGHT = 0.94f;  // 20
    constexpr float UPRIGHT = 0.8f;
    constexpr float ON_GROUND = 1.2f;  // metres above the middle of the road: it may be lower at its sides
    constexpr float SLIDES = 1;        // metres a second
    const CarBeside& beside = car.state.beside;
    const Axes& axes = car.body.axes_next;
    Vec2f front = RR_vec3ToVec2(axes.x);
    RR_vec2Normalize(front);
    const float along = RR_vec2Dot(front, RR_bezier2Tangent(path.nodeCurve(car.node), RR_clampF(car.t, 0, 1))) * car.dir;
    const float sideways = RR_vec3Dot(car.body.vel, axes.y);
    return beside.is_on_road && std::fabs(beside.height) < ON_GROUND && axes.z.z > UPRIGHT && along > (is_brought ? NEARLY_STRAIGHT : STRAIGHT) && std::fabs(sideways) < SLIDES &&
           ownSpeed(car) > -SLIDES;
}

// Whether it is so close to one of the traffic that drives at another speed that both would stop dead: see shareSpeeds in traffic.cpp.
bool wouldTouch(const World& world, const TrackPath& path, const Vehicle& car) {
    constexpr float ROOM = 1.5f;       // metres
    constexpr float SIDE_ROOM = 1.1f;
    constexpr float SAME_SPEED = 2;    // metres a second
    constexpr float SOON = 0.2f;       // seconds
    return std::ranges::any_of(world.race.traffic, [&](VehicleId id) {
        const Vehicle* const other = world.vehicles.find(id);
        if (other == nullptr || other->is_free) {
            return false;
        }
        const float closing_speed = std::fabs(other->dir * other->body.speed - car.dir * ownSpeed(car));
        return closing_speed > SAME_SPEED && std::fabs(other->offset - car.offset) < (other->width + car.width) * 0.5f + SIDE_ROOM &&
               std::fabs(gapAlong(path, car.dist, other->dist)) < (other->length + car.length) * 0.5f + ROOM + closing_speed * SOON;
    });
}

// How it would drive as one of the traffic from now on. Nothing if it can't be one yet.
std::optional<DriveMode> modeInTraffic(const World& world, const TrackPath& path, const Vehicle& car, bool is_brought) {
    // On the last curve they stand at once: whoever still drives there would stop dead. On the first ones they brake and stand for good,
    // and one that drives along with the race would never get away from there.
    const bool would_stop = car.node >= path.lastCurve() || (car.node < 3 && car.dir > 0);
    const bool stops_there = would_stop && std::fabs(ownSpeed(car)) > 1;
    if (car.off_world || stops_there || !looksAlong(path, car, is_brought) || wouldTouch(world, path, car)) {
        return std::nullopt;
    }
    const PathNode& node = path.nodes[static_cast<std::size_t>(car.node)];
    for (const DriveMode mode : {car.new_mode, DriveMode::LANE}) {
        if (isPlaceFor(mode, node, car)) {
            return mode;
        }
    }
    return std::nullopt;
}

void becomeTraffic(const World& world, Vehicle& car, DriveMode mode) {
    Body& body = car.body;
    car.is_free = false;
    car.mode = car.new_mode = mode;
    car.lane_side = car.dir;
    body.speed = body.speed_next = RR_maxF(ownSpeed(car), 0);
    body.vel = body.vel_next = RR_vec3Scale(body.axes_next.x, body.speed);
    car.target_speed = body.speed;
    car.accel = world.content.ride_tuning.gravity;
    car.level_side = {body.axes.y.x, body.axes.y.y, 0};
    RR_vec3Normalize(car.level_side);
    car.state = {};
    giveTask(world, car, CarTask::NONE);
}

void comeBack(const World& world, const TrackPath& path, Vehicle& car) {
    const bool is_brought = car.state.way.is_done;
    if (const std::optional<DriveMode> mode = path.nodes.empty() ? std::nullopt : modeInTraffic(world, path, car, is_brought)) {
        becomeTraffic(world, car, *mode);
    } else if (is_brought) {
        // Its driver has done its part, but it isn't in its lane: once more. It is still on its way since then.
        const std::uint32_t since = car.orders.task_step;
        car.orders.task = CarTask::NONE;
        giveTask(world, car, CarTask::REJOIN);
        car.orders.task_step = since;
    }
}

// --- For one that doesn't find back ---

bool isSeen(const World& world, const Vec2f& place) {
    constexpr float NEAR = 300;  // metres: the original's traffic comes a little further ahead than that
    for (const auto [id, rider] : world.riders) {
        if (isSomebodys(rider) && RR_vec2DistanceSq(RR_vec3ToVec2(rider.body.body.pos), place) < NEAR * NEAR) {
            return true;
        }
    }
    return false;
}

bool isRoadFree(const World& world, const TrackPath& path, const Vehicle& car, float dist, const Vec2f& place) {
    constexpr float VEHICLE_ROOM = 40;
    constexpr float RIDER_ROOM = 60;
    for (const auto [id, other] : world.vehicles) {
        const bool is_elsewhere = other.is_free && !other.state.beside.is_on_road;
        if (&other != &car && !is_elsewhere && std::fabs(gapAlong(path, dist, other.dist)) < VEHICLE_ROOM + other.length) {
            return false;
        }
    }
    for (const auto [id, rider] : world.riders) {
        if (isOutside(rider) && RR_vec2DistanceSq(RR_vec3ToVec2(rider.machine.body.pos), place) < RIDER_ROOM * RIDER_ROOM) {
            return false;
        }
    }
    return true;
}

// The nearest place on the race's road where it can become one of the traffic unseen.
std::optional<TrackSpot> unseenPlace(const World& world, const TrackPath& path, const Vehicle& car) {
    constexpr float STEP = 25;     // metres
    constexpr int FIRST_NODE = 4;  // before and after these the traffic stands: see mindRoadEnds in traffic.cpp
    const int end_node = path.nodeCount() - 5;
    const float own_dist = RR_minF(car.dist, path.path_length);
    for (float away = 0; away < path.path_length; away += STEP) {
        for (const float dist : {own_dist + away, own_dist - away}) {
            if (!(dist > 0) || dist > path.path_length) {
                continue;
            }
            const std::optional<TrackSpot> spot = RR_roadSpotFind(path, dist);
            if (!spot || spot->node < FIRST_NODE || spot->node >= end_node) {
                continue;
            }
            const Vec2f place = middleAt(path, {spot->node, spot->t});
            if (!isSeen(world, place) && isRoadFree(world, path, car, dist, place)) {
                return spot;
            }
        }
    }
    return std::nullopt;
}

// Not all roads lead to the race's, and a car may be caught between rocks. If it isn't back after a while it is put there, as soon as no
// player can see it vanish or come.
void comeBackUnseen(const World& world, const TrackPath& path, Vehicle& car) {
    constexpr float PATIENCE = 30;  // seconds
    const auto rate = static_cast<std::uint32_t>(world.rules.steps_per_second);
    const bool looks_now = (world.step + static_cast<std::uint32_t>(car.number)) % rate == 0;
    const float waited = static_cast<float>(world.step - car.orders.task_step) * world.rules.stepSeconds();
    if (!looks_now || waited < PATIENCE || isSeen(world, RR_vec3ToVec2(car.body.pos_next))) {
        return;
    }
    if (const std::optional<TrackSpot> spot = unseenPlace(world, path, car)) {
        placeOnPath(car, path, *spot, world.content.ride_tuning.gravity);
        car.off_world = false;
        RR_objInit(car.obj[0]);
        RR_objInit(car.obj[1]);
        becomeTraffic(world, car, DriveMode::LANE);
    }
}

}  // namespace

void takeOver(const World& world, Vehicle& car) {
    const bool is_on_way_back = car.is_free && (car.is_roaming || car.state.duty.goes_back || car.orders.task == CarTask::REJOIN);
    if (car.is_free && !is_on_way_back) {
        return;
    }
    if (car.chase == CarChase::CHOSEN) {
        endChase(car);
    }
    if (is_on_way_back) {
        car.state.duty = {};
        car.is_roaming = false;
    } else {
        car.is_free = true;
        car.state = {};
        car.state.motion.needs_ground = !car.obj[0].now.triangle;
        car.body.vel = car.body.vel_next = RR_vec3Scale(car.body.axes_next.x, car.body.speed);
        lieAsTraffic(car);
    }
    giveTask(world, car, CarTask::DRIVE);
}

void giveBack(const World& world, Vehicle& car) {
    if (!car.is_free) {
        return;
    }
    if (car.chase == CarChase::CHOSEN) {
        endChase(car);
    }
    car.state.duty = {};
    car.orders.has_controls = false;  // with them it would never get to its lane
    car.orders.controls = {};
    if (modeRules(world).roams) {
        car.is_roaming = true;  // there the traffic drives on all roads
        giveTask(world, car, CarTask::DRIVE);
        return;
    }
    giveTask(world, car, CarTask::REJOIN);
    if (const TrackPath* const path = racePathOf(world)) {
        comeBack(world, *path, car);
    }
}

bool comesBack(const Vehicle& car) { return car.is_free && car.orders.task == CarTask::REJOIN && !car.orders.has_controls; }

VehicleId addFreeCar(World& world, int model, const Vec3f& pos, float heading) {
    const VehicleId id = addVehicleAt(world, model, pos, heading);
    if (Vehicle* const car = world.vehicles.find(id)) {
        car->is_free = true;
        findPlaceOnPath(world, *car);
    }
    return id;
}

void findPlaceOnPath(const World& world, Vehicle& car) {
    if (const TrackPath* const path = racePathOf(world)) {
        const WayPlace place = nearestPlace(*path, RR_vec3ToVec2(car.body.pos_next));
        car.node = place.node;
        car.t = place.t;
    }
}

void stepFreeCar(Ride& ride, Vehicle& car) {
    const bool has_driver = std::exchange(car.orders.has_driver, false);
    const bool is_steered = car.orders.has_controls || has_driver;
    CarControls controls = is_steered ? car.orders.controls : driveCar(ride, car);
    if (!is_steered && mindsRiders(ride.world, car)) {
        brakeForRiders(ride.world, car, controls);
    }
    moveCar(ride, car, controls);
    updateBeside(ride, car);
    if (comesBack(car)) {
        comeBack(ride.world, ride.path, car);
        if (car.is_free && !ride.path.nodes.empty()) {
            comeBackUnseen(ride.world, ride.path, car);
        }
    }
}

void tidyCarOrders(World& world) {
    for (auto [id, car] : world.vehicles) {
        if (hasLeft(world, car.orders.aim)) {
            giveTask(world, car, CarTask::DRIVE);
        }
    }
}

namespace {

// Not for NaN either.
bool isUpTo(float value, float most) { return value >= 0 && value <= most; }
bool isWithin(float value, float most) { return std::fabs(value) <= most; }
bool isWhole(const CarBeside& beside) {
    constexpr float MOST = 1e6f;  // metres, and metres a second
    return isWithin(beside.height, MOST) && isWithin(beside.along_speed, MOST) && isWithin(beside.side_speed, MOST) && isUpTo(beside.half_length, MOST) && isUpTo(beside.half_width, MOST);
}
bool isWhole(const CarControls& controls) { return isWithin(controls.steer, 1) && isUpTo(controls.throttle, 1) && isUpTo(controls.brake, 1); }

}  // namespace

bool isWhole(const CarOrders& orders) {
    return isWithin(orders.offset, FARTHEST_ORDER) && isUpTo(orders.speed, FASTEST_ORDER) && isUpTo(orders.most_speed, FASTEST_ORDER) && isUpTo(orders.distance, FARTHEST_ORDER) &&
           isWhole(orders.aim) && isWhole(orders.controls);
}

bool isWhole(const CarValues& values) {
    return std::ranges::all_of(CAR_VALUES, [&](const CarValueRange& range) { return values.*range.member >= range.least && values.*range.member <= range.most; });
}

bool isWhole(const CarState& state) {
    return isWhole(state.motion.controls) && isWhole(state.motion) && isWhole(state.beside) && isUpTo(state.duty.waited, 1e6f);
}
