// What a free vehicle has besides that of the traffic. Plain data in Vehicle.
#pragma once

#include <array>
#include <cstdint>

#include "game/cars/car_orders.hpp"

// Of its physics: only car_physics.cpp changes it.
struct CarMotion {
    CarControls controls;  // that it was moved with in the last step: its brake lights and its engine's sound go by them
    float steer_angle = 0;  // of the front wheels in radians, above 0 to the left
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

struct CarState {
    CarMotion motion;
    CarWay way;
};
