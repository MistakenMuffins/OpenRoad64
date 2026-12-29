#include "game/cars/car_driver.hpp"

#include <algorithm>
#include <cmath>

#include "game/cars/car_self.hpp"
#include "game/cars/car_tasks.hpp"

namespace {

bool isSame(const Aim& a, const Aim& b) {
    return a.kind == b.kind && a.rider == b.rider && a.person == b.person && a.vehicle == b.vehicle && RR_vec3DistanceSq(a.place, b.place) == 0;
}

}  // namespace

void giveTask(const World& world, Vehicle& car, CarTask task, const Aim& aim, float distance) {
    CarOrders& orders = car.orders;
    CarWay& way = car.state.way;
    if (orders.task == task && (task == CarTask::TURN_ROUND || (isSame(orders.aim, aim) && orders.distance == distance))) {
        return;  // it does that already
    }
    // Where it is, and what it has got stuck at, stays as it is.
    CarWay fresh;
    fresh.curve = way.curve;
    fresh.t = way.t;
    fresh.is_against = way.is_against;
    fresh.next_ends = way.next_ends;
    fresh.tries = way.tries;
    fresh.road_curve = way.road_curve;
    fresh.road_t = way.road_t;
    fresh.road_height = way.road_height;
    if (task == CarTask::TURN_ROUND) {
        fresh.next_task = orders.task;
        fresh.next_aim = orders.aim;
        fresh.next_distance = orders.distance;
    }
    way = fresh;
    orders.task = task;
    orders.aim = aim;
    orders.distance = distance;
    orders.task_step = world.step;
}

CarControls driveCar(Ride& ride, Vehicle& car) {
    if (!isWhole(car.state.way, ride.world)) {
        car.state.way = {};  // the world has other roads now
    }
    CarSelf self(ride, car);
    return doTask(self);
}

bool isWhole(const CarWay& way, const World& world) {
    constexpr int MOST_TRIES = 1000000;
    constexpr float LONGEST_TIME = 1e6f;  // seconds
    const RoadMap* const roads = world.content.road_map.get();
    const int curves = roads != nullptr ? roads->curveCount() : 0;
    const int ends = roads != nullptr ? roads->endCount() : 0;
    const auto is_place = [&](int curve, float t) { return curve >= NO_CURVE && curve < curves && t >= 0 && t <= 1; };
    const auto is_way = [&](int end) { return end == NO_END || (end >= 0 && end < ends && roads->roadLength(end / 2) > 0); };
    const auto is_time = [&](float time) { return time >= 0 && time <= LONGEST_TIME; };  // not for NaN either
    return is_place(way.curve, way.t) && is_place(way.aim_curve, way.aim_t) && is_place(way.road_curve, way.road_t) && std::ranges::all_of(way.next_ends, is_way) &&
           way.aim_road >= -1 && std::fabs(way.road_height) <= FARTHEST_ORDER && way.move_side >= -1 && way.move_side <= 1 && is_time(way.move_time) &&
           is_time(way.turn_time) && is_time(way.stuck_time) && is_time(way.wait_time) && is_time(way.free_time) && way.tries >= 0 && way.tries <= MOST_TRIES &&
           isWhole(way.next_aim) && way.next_distance >= 0 && way.next_distance <= FARTHEST_ORDER;
}
