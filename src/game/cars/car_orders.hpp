// What mods tell a vehicle to do. Plain data in Vehicle: the host's scripts set it between two steps, it goes to every PC like the rest
// of the World, and each step follows it until somebody changes it. Without any of it a vehicle drives as in the original, to the last bit.
//
// From small to complete:
//   - decisions: it stays one of the traffic, but its place on the road or its speed is another;
//   - free: it is taken over from the traffic (free_cars.hpp). From then on it has a real car's physics (car_physics.hpp), is bound to
//     no lane, road or race, and does a task (car_driver.hpp), or
//   - what its controls say: a mod's, or those of a rider who sits in it (seats.hpp).
#pragma once

#include <cstdint>

#include "game/riders/orders.hpp"

// How far the pedals are down and where the wheel is.
struct CarControls {
    float steer = 0;     // -1 to 1: to the right, as in RiderInput
    float throttle = 0;  // 0 to 1. With `reverses` it drives backwards
    float brake = 0;     // 0 to 1
    bool reverses = false;
    bool has_handbrake = false;  // on the rear wheels only: they slide
};

enum class CarTask : std::uint8_t {
    NONE,         // it brakes and stands, wherever it is
    DRIVE,        // along the roads in its lane; at junctions it chooses its way
    FOLLOW,       // behind the aim, `distance` metres away
    CHASE,        // to the aim as fast as it can, also off the road, and into it
    FLEE,         // away from the aim, until it is `distance` metres away
    GO_TO,        // to the aim, also off the road, and stops there
    TURN_ROUND,   // turns on the road, forwards and backwards if it has to, then goes on with what it did before
    PULL_OVER,    // stops at the side of the road and stays there
    REJOIN,       // back to a lane of the race's road: there it becomes one of the traffic again
};
constexpr int CAR_TASK_COUNT = 9;

// Whether it brakes for riders and people who stand or are slow in its way, and waits. The original's traffic never does.
enum class MindsRiders : std::uint8_t {
    USUAL,  // as RaceRules::traffic_minds_riders says; but those who chase or flee don't
    YES,
    NO,
};
constexpr int MINDS_RIDERS_COUNT = 3;

struct CarOrders {
    // --- Single decisions, for the traffic and for free ones that do a task ---
    bool has_offset = false;
    float offset = 0;      // metres to the right of the middle of the road, as it sees it itself
    float speed = 0;       // so fast, in metres a second, where the road allows it. 0: its own decision
    float most_speed = 0;  // never faster. 0: no such limit
    bool minds_others = true;  // false: it brakes for no other vehicle and drives round none
    MindsRiders minds_riders = MindsRiders::USUAL;

    // --- A task, only for free ones ---
    CarTask task = CarTask::NONE;
    Aim aim;
    float distance = 0;           // 0: as usual for the task
    std::uint32_t task_step = 0;  // World::step when it began

    // --- Everything, only for free ones ---
    bool has_controls = false;
    CarControls controls;
    // In the step that runs now `controls` are those of the rider at its wheel (seats.hpp). A mod's own, above, go before them.
    bool has_driver = false;
};
