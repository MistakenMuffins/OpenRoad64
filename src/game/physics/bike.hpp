// A bike and how it moves. From the decomp's src/physics/bike.h and bike.c.
//
// Members that end in _next are the bike as it will be after this step, see body.hpp.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "game/core/enum_array.hpp"
#include "game/core/vec.hpp"
#include "game/physics/blame.hpp"
#include "game/physics/body.hpp"
#include "game/physics/ground.hpp"
#include "game/physics/tuning.hpp"
#include "game/vehicle_id.hpp"

struct BikeKind;
struct Ride;

enum class BikeState : std::uint8_t {
    STOPPED,
    RIDING,
    REAR_SLIDE,  // the rear wheel slides
    FRONT_SLIDE,
    SLIDING,  // both do
    BURNOUT,  // the front wheel stands, the rear one spins
    AIRBORNE,
    WHEELIE,
    STOPPIE,
    WHEELIE_SLIDE,  // a wheelie, and the rear wheel slides
    STOPPIE_SLIDE,
    DOWN_BODY,  // fallen: slides on its middle
    DOWN_FRONT,
    DOWN_REAR,
};

enum class WheelState : std::uint8_t { STOPPED, ROLLING, SLIDING, AIR };

enum class WheelPlace : std::uint8_t { FRONT, REAR };
constexpr std::size_t WHEEL_COUNT = 2;

// The points of a bike that can touch the ground.
enum class BikePoint : std::uint8_t { FRONT_WHEEL, REAR_WHEEL, BODY, FRONT_END, REAR_END };
constexpr std::size_t BIKE_POINT_COUNT = 5;
template <typename T>
using BikePointArray = EnumArray<T, BikePoint, BIKE_POINT_COUNT>;

// How deep a point is in the ground (Bike::depth; below 0: how high above it).
constexpr float GROUND_DEPTH_AIR = -0.3f;   // higher than this it is in the air
constexpr float GROUND_DEPTH_MAX = 0.15f;   // deeper than this the ground hits back
constexpr float GROUND_DEPTH_NONE = -10;    // nobody looked: the point points up
constexpr float MAX_WATER_DEPTH = 1.3f;     // how far Bike::water_depth lets it sink

constexpr float RPM_TO_RADIANS = 0.10471976f;  // turns a minute to radians a second
constexpr float RADIANS_TO_RPM = 9.549296f;

// A wheel, and where it touches the ground.
struct BikeWheel {
    bool is_front = false;
    float radius = 0;
    float hit_radius = 0;  // also its height above the ground
    float moment = 0;      // how hard it is to spin
    float max_sin_slip_angle = 0;
    float slide_friction = 0;
    float grip_friction = 0;
    WheelState state = WheelState::ROLLING;
    WheelState new_state = WheelState::ROLLING;
    float omega = 0;  // how fast it spins, in radians a second
    float theta = 0;  // how far it has turned
    float torque = 0;
    Vec3f prev_pos;  // pos of the last step
    Vec3f pos;
    Vec3f pos_next;
    Vec3f arm;  // from the body's pos
    Vec3f arm_next;
    Vec3f vel;
    Vec3f vel_next;
    float speed_next = 0;
    Vec3f force;  // x forward, y sideways, z along the ground's normal
    Vec3f normal_axis;
    Vec3f side_axis;
    float sliding_fract = 0;
    float slide_timer = 0;
    float slide_side_drag = 0;
    float grip_side_drag = 0;
    float jam_timer = 0;
    bool jammed = false;  // somebody's weapon is in it
};

// What mods have changed about a rider and their bike: each number of the original is multiplied by these. 1 changes nothing, not even
// the last bit.
struct RiderValues {
    float grip = 1;      // of the tires
    float power = 1;     // of the engine
    float top_speed = 1;
    float gravity = 1;
    float damage_taken = 1;  // by the rider, and by the bike in a crash
    float damage_dealt = 1;  // to other riders
    bool operator==(const RiderValues&) const = default;
};
// By their names for scripts, and from where to where they go: a race still works with any of them.
struct RiderValueRange {
    const char* name;
    float RiderValues::*member;
    float least, most;
};
inline constexpr RiderValueRange RIDER_VALUES[] = {{"grip", &RiderValues::grip, 0.05f, 10},           {"power", &RiderValues::power, 0, 10},
                                                   {"top_speed", &RiderValues::top_speed, 0.1f, 3},   {"gravity", &RiderValues::gravity, 0.05f, 5},
                                                   {"damage_taken", &RiderValues::damage_taken, 0, 1000}, {"damage_dealt", &RiderValues::damage_dealt, 0, 1000}};

struct Bike {
    RiderId racer;  // whose it is
    RiderValues values;
    BikeParams params;  // the kind's, some of them changed by RR_bikeReset
    float speed_scale = 1;  // above 1 to catch up
    float gravity_scale = 1;
    float air_gravity_scale = 1;
    float grip = 0;  // the lower grip_friction of the two wheels
    Blame blame;

    // Its axes on the ground: they follow the ground and the heading, not how far the bike leans.
    Vec3f forward_axis;
    Vec3f normal_axis;
    Vec3f side_axis;
    Vec3f level_side;  // the side without the ground's tilt
    Vec3f wheel_force;

    BikeState state = BikeState::RIDING;
    BikeState new_state = BikeState::RIDING;  // for the next step
    Body body;
    EnumArray<BikeWheel, WheelPlace, WHEEL_COUNT> wheel;

    // --- The engine ---
    int gear = 1;
    float rpm = 0;
    float desired_rpm = 0;
    float avg_rpm = 0;        // smoothed, the one shown and heard
    bool engine_off = false;  // at the start
    float start_timer = 0;    // since he started it
    float brake_timer = 0;    // how long the brake is held
    bool auto_shift = false;

    // --- Leaning and turning ---
    float desired_roll = 0;
    float safe_angle = 0;  // how far it can lean to either side of safe_center
    float safe_center = 0;
    float max_turn_angle = 0;  // of the front wheel
    float turn_angle = 0;
    float lean_spring_fract = 1;  // falls in the air, comes back to 1 on the ground
    float drag_factor = 1;        // less behind another bike

    // --- The ground below it ---
    float terrain_pitch = 0;
    float bank_angle = 0;  // how far the ground tilts sideways
    float sin_bank_angle = 0;
    float cos_bank_angle = 1;
    float sin_slip_angle = 0;  // between where it goes and where it points
    float cos_slip_angle = 1;
    BikePointArray<GroundPoint> obj;
    BikePointArray<float> depth;         // how deep in the ground; below 0: above it
    BikePointArray<Surface> prev_surface;  // what they were on in the last step
    BikePointArray<bool> on_top;           // on a wall or something else that stands around ...
    BikePointArray<float> top;             // ... which is this high
    BikePointArray<VehicleId> vehicle_under;  // the vehicle that a point is on, before anything in on_top
    bool off_world = false;  // no ground found
    float water_depth = 0;   // grows with the time spent in water

    // --- Its parts ---
    Vec3f front_arm;  // from the body's pos_next to its front end
    Vec3f rear_arm;
    Vec3f front_pos;
    Vec3f rear_pos;
    float front_reach = 0;  // how long the arms are
    float rear_reach = 0;
    float rear_dx = 0;  // in a wheelie, the rear wheel touches the ground further back
    float rear_dz = 0;
    float rear_ground_z = 0;
    float front_sus_travel = 0;  // of the suspension
    float rear_sus_travel = 0;

    // --- What it is doing, in seconds ---
    float wheelie_timer = 0;
    float crash_timer = 0;
    float crash_anim_timer = 0;
    float airborne_timer = 0;
    float ground_timer = 0;
    float slide_timer = 0;
    bool extend_crash = false;  // he wants to stay down longer
    bool tumbling = false;      // crashed
    bool rider_on = false;
    bool on_side = false;
    bool hit_hard = false;
    int hop_step = 0;   // 1: just thrown over something, then 2, 3, 0
    Vec3f spin_angles;  // turned so far about each axis, for the stunts

    float health = 0;
    float max_health = 0;
    float speed_factor = 1;
    float odometer = 0;
    EnumArray<std::uint8_t, Weapon, WEAPON_COUNT> weapon_count;  // how many of each he carries

    // --- Only for looks ---
    float speedometer = 0;
    float anim_lean = 0;
    int slide_anim = 0;  // 0 or 1
    float stick_pitch = 0;  // the stick's y as 0 to 1
    Vec3f draw_pos;
    Vec3f draw_rear_pos;
};

// Loads the mass, inertia, spheres and so on of a bike's body, as they are without a rider.
void RR_bodyLoadParams(Body& body, const BodyParams& params);
// Sets a bike up for a race. RR_bikePlace has to follow, as after RR_bikeReset.
void RR_bikeInit(const Ride& ride, Bike& bike, const BikeKind& kind, bool is_cop);
// Makes it as good as new, for the start or when it is put back on the road. Its health stays, except in
// the modes where nobody is ever out.
void RR_bikeReset(const Ride& ride, Bike& bike, const BikeKind& kind);
// Puts it on the ground, facing `yaw` and going at that speed. Of several grounds, one above the other, it takes the
// highest below `from_height`; if there is none, the lowest.
void RR_bikePlace(const Ride& ride, Bike& bike, const Vec2f& pos, float yaw, float speed, float from_height = LOWEST_GROUND);

// Works out where all its parts are, once its body has moved.
void RR_bikeUpdateAxes(Bike& bike);
// Finds the ground under where it will be, for the forces of the next step.
void RR_bikeFindGround(const Ride& ride, Bike& bike);
// How high that is what one of its points stands on instead of the ground: a vehicle, a wall or another thing.
enum class StepEnd : std::uint8_t { NOW, NEXT };  // vehicles move
std::optional<float> topBelow(const Ride& ride, const Bike& bike, BikePoint point, StepEnd when);
