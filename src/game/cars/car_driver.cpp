#include "game/cars/car_driver.hpp"

#include <cmath>

#include "game/core/angles.hpp"
#include "game/riders/way.hpp"

namespace {

bool isSame(const Aim& a, const Aim& b) {
    return a.kind == b.kind && a.rider == b.rider && a.person == b.person && a.vehicle == b.vehicle && RR_vec3DistanceSq(a.place, b.place) == 0;
}

}  // namespace

void giveTask(const World& world, Vehicle& car, CarTask task, const Aim& aim, float distance) {
    CarOrders& orders = car.orders;
    if (orders.task == task && isSame(orders.aim, aim) && orders.distance == distance) {
        return;
    }
    orders.task = task;
    orders.aim = aim;
    orders.distance = distance;
    orders.task_step = world.step;
    car.state.way = {};
}

// To begin with: along the race's road only, in the direction that it has.
CarControls driveCar(Ride& ride, Vehicle& car) {
    constexpr float USUAL_SPEED = 20;
    if (car.orders.task != CarTask::DRIVE || ride.path.nodes.empty()) {
        return {.brake = 1};
    }
    const Vec2f own = RR_vec3ToVec2(car.body.pos_next);
    const RoadAhead road(ride.path, {car.node, RR_clampF(car.t, 0, 1)}, car.dir < 0, 40);
    const RoadSpot spot = road.spotAt(8 + car.body.speed * 0.6f);
    const Vec2f way = RR_vec2Sub(spot.at(car.orders.has_offset ? car.orders.offset : spot.right * 0.5f), own);
    const float turn = RR_angleDiff(RR_atan2Fast(way.y, way.x), car.body.euler_next.z);
    const float speed = car.orders.speed > 0 ? car.orders.speed : USUAL_SPEED * car.speed_scale;
    return {.steer = RR_clampF(-turn * 2, -1, 1), .throttle = car.body.speed < speed ? 1.0f : 0.0f, .brake = car.body.speed > speed + 2 ? 0.5f : 0.0f};
}
