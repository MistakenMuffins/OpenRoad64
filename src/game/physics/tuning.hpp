// The numbers that make the bikes ride as they do. All of them come from the player's ROM
// (src/assets/ride_tuning.cpp); a mod can change them before a race.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "assets/world_map.hpp"  // for Surface
#include "game/core/enum_array.hpp"
#include "game/core/vec.hpp"
#include "game/physics/weapon.hpp"
#include "game/race/gang.hpp"

// How fast the race is. The original has one for each level of the Big Game and three special ones.
enum class RaceLevel : std::uint8_t { LEVEL_1, LEVEL_2, LEVEL_3, LEVEL_4, LEVEL_5, SCOOTER, INSANITY, COP };
constexpr std::size_t RACE_LEVEL_COUNT = 8;

// What rubs on the ground. The tires get better with the level.
enum class FrictionKind : std::uint8_t { NONE, PERSON, TIRE_1, TIRE_2, TIRE_3, TIRE_4, TIRE_5, MACHINE };
constexpr std::size_t FRICTION_KIND_COUNT = 8;

// How a rider sits.
enum class SeatKind : std::uint8_t { SPORT, CRUISER };
constexpr std::size_t SEAT_KIND_COUNT = 2;

// --- A kind of bike ---

struct Sphere {
    Vec3f middle;  // from the body's middle, along its axes
    float radius = 0;
};

// How a body moves and where it can be hit.
struct BodyParams {
    static constexpr int MAX_SPHERES = 3;

    float mass = 0;
    float radius = 0;
    float max_radius = 0;  // from the middle to the farthest point
    Vec3f inertia;         // how hard it is to turn about each of its axes
    Vec3f inv_inertia;     // 1 / inertia
    FrictionKind friction_kind = FrictionKind::NONE;
    float drag_scale = 0;
    int sphere_count = 0;
    std::array<Sphere, MAX_SPHERES> spheres;
};

// Lengths are in metres, angles in radians, torques in Nm.
struct BikeParams {
    static constexpr int GEAR_COUNT = 7;  // 0 is reverse, which nothing uses

    float max_rpm = 0;
    float peak_rpm = 0;       // where the torque is highest
    float max_torque = 0;
    float idle_torque = 0;    // at 1000 rpm
    float redline_torque = 0;  // at max_rpm
    float max_braking_torque = 0;
    float max_braking_time = 0;  // seconds until the brake is fully on
    float cg_height = 0;         // of the middle, above the ground
    float nose_height = 0;       // of the two ends, above the middle
    float tail_height = 0;
    float nose_radius = 0;
    float tail_radius = 0;
    float wheelbase = 0;
    float rider_x = 0;  // where the rider sits, along the bike
    float rider_height = 0;
    float reduction = 0;  // engine turns for each turn of the wheel, before the gear's ratio
    int min_gear = 0;
    int max_gear = 0;
    std::array<float, GEAR_COUNT> gear_ratio{};
    float wheelie_spring = 0;  // times the angle still to go: the torque that lifts the front
    float wheelie_angle = 0;
    float stoppie_spring = 0;  // the same for the rear, back down to stoppie_angle
    float stoppie_angle = 0;
    float air_roll_spring = 0;  // these turn the bike to where the stick wants it in the air
    float air_pitch_spring = 0;
    float air_yaw_spring = 0;
    float max_slide_time = 0;  // limit of the wheels' slide_timer
};

// Everything of a kind of bike that the physics uses.
struct BikeTuning {
    BikeParams bike;
    BodyParams body;
    // The original works these two out from the bike's number: odd ones have more health and so on.
    float extra_health = 0;
    float air_gravity_scale = 1;  // how hard it falls
    bool is_cruiser = false;      // its rider leans back
    Gang gang = Gang::NONE;       // whose bikes are like it: of a player who is in no gang. Decides who rides against them
};

// --- The same for all bikes ---

struct Friction {
    float grip = 0;
    float slide = 0;
};

// What a kind of ground does to whatever is on it.
struct SurfaceTuning {
    Friction friction;     // times that of the tire or body
    float roll_drag = 0;
    float height = 0;      // water lies lower than its triangles
    float bounce = 0;      // 1 or more also makes sparks
};
using SurfaceTunings = EnumArray<SurfaceTuning, Surface, SURFACE_COUNT>;

struct LevelTuning {
    float bike_health = 0;
    float lean_spring_scale = 0;
    float lean_spring_air = 0;   // the part of it left in the air
    float slide_time_scale = 0;  // times BikeParams::max_slide_time
    float extra_slip_angle = 0;  // degrees over 45 that a tire can slip sideways before it slides
    FrictionKind tire = FrictionKind::NONE;
    float grip = 1;             // times everybody's weight
    float top_speed = 0;        // about what its bikes reach, in metres a second
    float rubber_band_gap = 0;  // so far behind the others a rider gets the most help
    EnumArray<Weapon, SeatKind, SEAT_KIND_COUNT> first_weapon;  // what a player begins with
};

// One of the moves of a rider who attacks. Times are parts of the move: 0 is its beginning, 1 its end.
struct AttackMoveTuning {
    float speed = 0;       // so much of the move in a second, once the arm comes down
    float windup_end = 0;  // the arm is up
    float hold_time = 0;   // where it waits while the button is held
    float next_from = 0;   // another move may begin
    float hit_start = 0;   // it can hit from here ...
    float hit_end = 0;     // ... to here
    AttackMove tap = AttackMove::NONE;  // what it turns into if the button is let go at once; NONE: it stays
    bool can_hold = false;
    Vec3f reach;           // where the blow lands, along the rider's axes
    float angle_start = 0;  // the blow turns from here ...
    float angle_end = 0;    // ... to here
    float radius = 0;       // of the hand
    bool jams_wheel = false;
    bool hits_rider = false;
    bool stuns = false;
    bool blinds = false;
};

struct WeaponTuning {
    float push = 0;
    float damage = 0;  // health; for what stuns or blinds: seconds
};

struct RideTuning {
    float gravity = 0;
    float air_gravity = 0;  // for what is in the air
    float drag = 0;         // times the speed
    float drag_sq = 0;      // times the speed squared
    EnumArray<Friction, FrictionKind, FRICTION_KIND_COUNT> friction;
    SurfaceTunings surfaces;
    EnumArray<LevelTuning, RaceLevel, RACE_LEVEL_COUNT> levels;
    EnumArray<EnumArray<AttackMoveTuning, AttackMove, ATTACK_MOVE_COUNT>, SeatKind, SEAT_KIND_COUNT> attack_moves;
    EnumArray<WeaponTuning, Weapon, WEAPON_COUNT> weapons;
};
