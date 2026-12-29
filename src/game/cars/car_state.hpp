// What a free vehicle has besides that of the traffic. Plain data in Vehicle.
#pragma once

#include <array>
#include <cstdint>

#include "game/cars/car_orders.hpp"

// What mods have changed about how it drives while it is free: each number of its CarTuning is multiplied by these. 1 changes nothing.
struct CarValues {
    float grip = 1;       // of the tires to the side: how hard it can turn
    float steering = 1;   // how far the front wheels turn when it is slow
    float power = 1;      // of the engine
    float braking = 1;
    float top_speed = 1;  // also backwards
    bool operator==(const CarValues&) const = default;
};
// By their names for scripts, and from where to where they go: the physics still works with any of them.
struct CarValueRange {
    const char* name;
    float CarValues::*member;
    float least, most;
};
inline constexpr CarValueRange CAR_VALUES[] = {{"grip", &CarValues::grip, 0.1f, 5}, {"steering", &CarValues::steering, 0.1f, 2}, {"power", &CarValues::power, 0, 10},
                                               {"braking", &CarValues::braking, 0.1f, 5}, {"top_speed", &CarValues::top_speed, 0.1f, 2}};

// Of its physics: only car_physics.cpp changes it. Where and how fast the car is, is in Vehicle::body.
struct CarMotion {
    CarControls controls;  // that it was moved with in the last step: its brake lights and its engine's sound go by them
    float steer_angle = 0;  // of the front wheels in radians, above 0 to the left
    // Taken over from the traffic before it ever had ground below it: its first step puts it on the ground, wherever that is.
    bool needs_ground = false;
    int wheels_down = 0;     // how many of the four are on the ground
    float slide = 0;         // how fast its tires slip over the ground, in metres a second; 0 while they hold
    float air_seconds = 0;   // since a wheel was last on the ground
    float still_seconds = 0;   // for so long it has stood still. Then it rests, until something moves it
    float helpless_seconds = 0;  // for so long it has lain on its side or its roof, or hung on something, and can't go on by itself
    float righting = 0;      // above 0 to 1: how far it is turned back onto its wheels
    bool was_righted = false;  // and that didn't help so far
};

// What it does besides driving on.
enum class CarMove : std::uint8_t {
    NONE,
    WAITS_TO_TURN,   // slowly on, until there is room to turn round
    TURNS_FORWARD,   // across the road
    TURNS_BACKWARD,  // the same in reverse, where the road is too narrow for one go
    BACKS_OFF,       // from what it got stuck at
    RUNS_UP,         // straight on, away from an aim that is too near to be reached in a curve
};
constexpr int CAR_MOVE_COUNT = 6;

// Of its driver: only the files of car_driver.hpp change it. Curves and ends are numbers in the RoadMap; -1: none.
struct CarWay {
    bool is_done = false;  // the task's aim is reached

    // --- Where it is and where it goes ---
    int curve = -1;           // the road that it drives on, or that it is beside
    float t = 0;
    bool is_against = false;  // from that road's last end to its first
    std::array<int, 3> next_ends = {-1, -1, -1};  // the roads that it has chosen to take then
    int aim_curve = -1;       // the same of its aim
    float aim_t = 0;
    int aim_road = -1;        // the aim's road when it chose its way
    bool has_no_way = false;  // no road leads there
    bool goes_straight = false;  // across country to the aim

    // --- What it does just now ---
    CarMove move = CarMove::NONE;
    float move_time = 0;       // seconds since that began
    std::int8_t move_side = 0;  // -1: to the left, 1: to the right
    float turn_time = 0;       // seconds since it began to turn round, however often it went to and fro

    // --- When it doesn't get on ---
    float stuck_time = 0;  // seconds with the throttle open and without getting anywhere
    float wait_time = 0;   // seconds behind something that is in the way
    float free_time = 0;   // seconds of good driving since
    int tries = 0;         // how often it has tried to get free
    int road_curve = -1;   // where it was last on a road, to be put back there
    float road_t = 0;
    float road_height = 0;

    // --- What it goes on with after TURN_ROUND ---
    CarTask next_task = CarTask::NONE;
    Aim next_aim;
    float next_distance = 0;
};

// How it lies there beside the race's road, for the riders and the traffic who meet it. Vehicle::dist and offset say where. Only
// beside_road.cpp changes it.
struct CarBeside {
    bool is_at_road = false;  // where the race's road or its shoulders are on a map, but maybe on a bridge above it, or below it
    bool is_on_road = false;  // on it, not above or below
    float height = 0;         // metres above it, if it is there
    float along_speed = 0;    // metres a second, as the race goes; below 0: against it
    float side_speed = 0;     // to the right of that
    float half_length = 0;    // metres that it takes up along the road, whichever way it looks, and across it
    float half_width = 0;
};

// Of a police car that startChase() has sent after somebody (traffic/traffic.hpp).
struct CarDuty {
    bool is_chasing = false;  // by CarTask::CHASE, as it couldn't do it as one of the traffic
    bool goes_back = false;   // it was only taken over for that, and is one of the traffic again when it is over
    float waited = 0;         // seconds that whom it is after has been behind it and hasn't come nearer
};

struct CarState {
    CarMotion motion;
    CarWay way;
    CarBeside beside;
    CarDuty duty;
};
