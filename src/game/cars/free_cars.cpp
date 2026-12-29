#include "game/cars/free_cars.hpp"

#include <cmath>

#include "game/cars/car_driver.hpp"
#include "game/cars/car_physics.hpp"
#include "game/race/racer_info.hpp"
#include "game/riders/way.hpp"
#include "game/traffic/spawn.hpp"

namespace {

// Where it is beside the race's road, for the riders and the traffic who look out for it there.
void updatePlace(const TrackPath& path, Vehicle& car) {
    if (path.nodes.empty()) {
        return;
    }
    const Vec2f pos = RR_vec3ToVec2(car.body.pos_next);
    const WayPlace place = followPlace(path, {car.node, RR_clampF(car.t, 0, 1)}, pos);
    const RoadSpot spot = RoadAhead(path, place, false, 0).here();
    RacerInfo info;
    RR_racerInfoReset(path, info);
    RR_racerInfoAdvance(path, info, place.node, place.t);
    car.node = info.node;
    car.t = info.t;
    car.node_length = info.node_length;
    car.node_dist = info.node_dist;
    car.dist = info.node_dist + info.t * info.node_length;
    car.offset = spot.offsetOf(pos);
    car.dir = RR_vec2Dot(spot.along, RR_vec3ToVec2(car.body.axes_next.x)) < 0 ? -1.0f : 1.0f;
}

}  // namespace

void takeOver(const World& world, Vehicle& car) {
    if (car.is_free) {
        return;
    }
    car.is_free = true;
    car.state = {};
    car.state.motion.needs_ground = !car.obj[0].now.triangle;
    giveTask(world, car, CarTask::DRIVE);
}

void giveBack(const World& world, Vehicle& car) {
    if (car.is_free) {
        giveTask(world, car, CarTask::REJOIN);
    }
}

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
    moveCar(ride, car, car.orders.has_controls ? car.orders.controls : driveCar(ride, car));
    updatePlace(ride.path, car);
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
bool isWhole(const CarControls& controls) { return isWithin(controls.steer, 1) && isUpTo(controls.throttle, 1) && isUpTo(controls.brake, 1); }

}  // namespace

bool isWhole(const CarOrders& orders) {
    return isWithin(orders.offset, FARTHEST_ORDER) && isUpTo(orders.speed, FASTEST_ORDER) && isUpTo(orders.most_speed, FASTEST_ORDER) && isUpTo(orders.distance, FARTHEST_ORDER) &&
           isWhole(orders.aim) && isWhole(orders.controls);
}

bool isWhole(const CarState& state) { return isWhole(state.motion.controls) && isWhole(state.motion); }
