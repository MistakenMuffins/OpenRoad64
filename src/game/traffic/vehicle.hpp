// A car, a truck or the like on the road. Plain data in World. From Traffic in the decomp's src/world/road.h; the
// functions are in traffic.hpp and spawn.hpp.
#pragma once

#include <array>
#include <cstdint>

#include "core/text_id.hpp"
#include "game/cars/car_signals.hpp"
#include "game/cars/car_state.hpp"
#include "game/object_lights.hpp"
#include "game/physics/body.hpp"
#include "game/physics/ground.hpp"
#include "game/race/standing.hpp"
#include "game/rider_id.hpp"
#include "game/vehicle_id.hpp"

// The numbers are the original's.
enum class VehicleKind : std::uint8_t {
    CAR = 1,
    PICKUP_TRUCK,  // and off-roaders
    TRUCK,
    POLICE_CAR,
    AMBULANCE,
};
constexpr int VEHICLE_KIND_COUNT = 5;  // from 1 on

// Where across the road it drives, and how fast it likes to. The numbers are the original's.
enum class DriveMode : std::uint8_t {
    LANE = 1,
    OVERTAKE,  // the police car that chases, with its siren; the others make way
    MIDDLE,    // nobody does it by themselves
    EDGE,
};
constexpr int DRIVE_MODE_COUNT = 4;  // from 1 on

// Whom a police car is after.
enum class CarChase : std::uint8_t {
    USUAL,   // the first one in the race, for as long as chase_time says
    NOBODY,  // by a mod's word, these two
    CHOSEN,  // Vehicle::chased
};
constexpr int CAR_CHASE_COUNT = 3;

// One that there is to choose from: a model with its size in metres. Content::vehicles has the original's 44.
struct VehicleModel {
    int object_kind = 0;  // in WorldMap::object_kinds: how it looks
    VehicleKind kind = VehicleKind::CAR;
    float height = 1;
    float width = 3;  // all of it, not half
    float length = 6;
    float speed_scale = 1;  // of the usual speed on the road
};

// One that a mod adds, of any model. The original's traffic never picks it.
struct AddedVehicle {
    TextId model;
    VehicleModel like;   // with its own size, and else as another one
    float mass = 0;      // kilograms; 0: as usual for its kind
    float front = 0;     // degrees: where the front of the model is, 0 is along its x and 90 along its y
    // The point of the model that is on the ground in the middle of the vehicle. The game's caboose is far from its own origin.
    Vec3f foot = {};
};
constexpr float LEAST_VEHICLE_MASS = 50, MOST_VEHICLE_MASS = 200'000;  // kilograms
constexpr float LEAST_VEHICLE_SIZE = 0.3f, MOST_VEHICLE_SIZE = 100;    // metres

struct Vehicle {
    int object_kind = 0;
    VehicleKind kind = VehicleKind::CAR;
    int added = -1;           // in Content::added_vehicles; -1: one of the original's
    int number = 0;           // counts up with each one of the race
    bool is_driving = true;   // false: it has left the world, and is taken out of the race at once
    bool off_world = false;   // no ground under it
    // Put there by addVehicle: it stays, however far away from the players it is, and doesn't count for how many there may be.
    bool is_kept = false;
    LightRules lights;

    // --- Its place on the path, as in RacerInfo ---
    float dir = 1;         // 1 drives along with the race, -1 comes the other way
    float offset = 0;      // how far it is to the right of the middle of the road
    float lane_side = 0;   // the side it keeps to: 1 or -1
    int node = 0;
    float t = 0;
    float node_length = 0;
    float node_dist = 0;
    float dist = 0;        // along the track
    int order = 0;         // its number in RaceState::traffic

    // --- Its size in metres ---
    float wheelbase = 3;
    float height = 1;
    float width = 3;
    float length = 6;
    float mass = 0;        // as in AddedVehicle

    // --- How it drives ---
    DriveMode mode = DriveMode::LANE;
    DriveMode new_mode = DriveMode::LANE;  // for the next step
    float speed_scale = 1;    // as in VehicleModel
    float target_speed = 0;
    float accel = 0;       // it brakes that hard, and speeds up with a quarter of it
    float chase_time = 0;  // for how many seconds a police car still chases
    CarChase chase = CarChase::USUAL;
    RiderId chased;
    ChaseEnd last_end = ChaseEnd::CALLED_OFF;  // of the last CHOSEN one

    Body body;                         // has no spheres: it collides as a box
    std::array<GroundPoint, 2> obj;    // the ground under its front and its back
    Vec3f ground_normal = {0, 0, 1};
    Vec3f level_side = {0, 1, 0};      // to its left, level
    // It is heard when it passes the first player nearer than this (squared). Below 0: it isn't.
    float pass_dist_sq = -100;

    // --- By a mod's word (game/cars) ---
    CarOrders orders;
    CarValues values;
    // Taken over from the traffic: it has a real car's physics and drives anywhere. Its place on the path is then where it is beside the
    // race's road, however far away, and `mode` and the speeds above don't count: they wait for the day when it is given back.
    bool is_free = false;
    // Free, but still one of the traffic: that of a free roam (race/roam.hpp). It leaves the race when no player is near.
    bool is_roaming = false;
    CarState state;
    CarSignals signals;
};
