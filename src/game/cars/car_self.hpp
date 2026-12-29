// What the functions of the driver are given: the car, what is asked of it, and the roads. Only for the files of car_driver.hpp.
#pragma once

#include "game/cars/car_tuning.hpp"
#include "game/physics/ride.hpp"
#include "game/race/road_map.hpp"

struct CarSelf {
    Ride& ride;
    Vehicle& car;
    CarOrders& orders;
    CarWay& way;
    const RoadMap& roads;  // may be empty
    CarTuning tuning;

    CarSelf(Ride& race, Vehicle& vehicle)
        : ride(race), car(vehicle), orders(vehicle.orders), way(vehicle.state.way), roads(roadsOf(race.world)), tuning(tuningOf(vehicle)) {}

    // As the last step left it: the physics goes on from pos_next.
    Vec2f pos() const { return RR_vec3ToVec2(car.body.pos_next); }
    // Where it looks, 1 long.
    Vec2f front() const {
        Vec2f front = RR_vec3ToVec2(car.body.axes_next.x);
        RR_vec2Normalize(front);
        return front;
    }
    // Where it goes: a car that slides doesn't go where it looks. Slowly it is the same, and backwards it is where it looks too.
    Vec2f course() const {
        constexpr float SLOW = 4;  // metres a second
        Vec2f course = RR_vec3ToVec2(car.body.vel);
        return speed() > SLOW && RR_vec2Normalize(course) > SLOW ? course : front();
    }
    float speed() const { return RR_vec2Dot(RR_vec3ToVec2(car.body.vel), front()); }  // below 0: it rolls backwards
    float seconds() const { return ride.length.seconds; }
    bool hasRoad() const { return way.curve != NO_CURVE; }
    MapPlace place() const { return {way.curve, way.t}; }

    bool isInHurry() const { return orders.task == CarTask::CHASE || (orders.task == CarTask::FLEE && !way.is_done); }

    // Not every car in the same step, for what takes a while and needn't be done always.
    bool looksNow(float every_seconds) const {
        const int steps = wholeSteps(every_seconds);
        return (ride.world.step + static_cast<std::uint32_t>(car.number)) % static_cast<std::uint32_t>(steps) == 0;
    }

private:
    int wholeSteps(float time) const {
        const int steps = static_cast<int>(time / ride.length.seconds);
        return steps > 1 ? steps : 1;
    }
    static const RoadMap& roadsOf(const World& world) {
        static const RoadMap NO_ROADS({});
        return world.content.road_map ? *world.content.road_map : NO_ROADS;
    }
};
