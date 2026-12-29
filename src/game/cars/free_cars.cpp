#include "game/cars/free_cars.hpp"

#include <algorithm>
#include <cmath>
#include <optional>

#include "game/cars/beside_road.hpp"
#include "game/cars/car_driver.hpp"
#include "game/cars/car_physics.hpp"
#include "game/cars/room_ahead.hpp"
#include "game/riders/way.hpp"
#include "game/traffic/spawn.hpp"
#include "game/traffic/traffic.hpp"

namespace {

const TrackPath* pathOf(const World& world) {
    const TrackKind* const track = world.content.tracks.find(world.track);
    return track != nullptr && track->path && !track->path->nodes.empty() ? track->path.get() : nullptr;
}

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
        // Its driver has done its part, but it isn't in its lane: once more.
        car.orders.task = CarTask::NONE;
        giveTask(world, car, CarTask::REJOIN);
    }
}

}  // namespace

void takeOver(const World& world, Vehicle& car) {
    const bool is_on_way_back = car.is_free && (car.state.duty.goes_back || car.orders.task == CarTask::REJOIN);
    if (car.is_free && !is_on_way_back) {
        return;
    }
    if (car.chase == CarChase::CHOSEN) {
        endChase(car);
    }
    if (is_on_way_back) {
        car.state.duty = {};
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
    giveTask(world, car, CarTask::REJOIN);
    if (const TrackPath* const path = pathOf(world)) {
        comeBack(world, *path, car);
    }
}

bool comesBack(const Vehicle& car) { return car.is_free && car.orders.task == CarTask::REJOIN && !car.orders.has_controls; }

VehicleId addFreeCar(World& world, int model, const Vec3f& pos, float heading) {
    const VehicleId id = addVehicleAt(world, model, pos, heading);
    if (Vehicle* const car = world.vehicles.find(id)) {
        car->is_free = true;
        // Its place on the path is looked for over all of it once, and then from there on.
        const TrackKind* const track = world.content.tracks.find(world.track);
        if (track != nullptr && track->path && !track->path->nodes.empty()) {
            const WayPlace place = nearestPlace(*track->path, RR_vec3ToVec2(pos));
            car->node = place.node;
            car->t = place.t;
        }
    }
    return id;
}

void stepFreeCar(Ride& ride, Vehicle& car) {
    CarControls controls = car.orders.has_controls ? car.orders.controls : driveCar(ride, car);
    if (!car.orders.has_controls && mindsRiders(ride.world, car)) {
        brakeForRiders(ride.world, car, controls);
    }
    moveCar(ride, car, controls);
    updateBeside(ride, car);
    if (comesBack(car)) {
        comeBack(ride.world, ride.path, car);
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

bool isWhole(const CarState& state) {
    return isWhole(state.motion.controls) && isWhole(state.motion) && isWhole(state.beside) && isUpTo(state.duty.waited, 1e6f);
}
