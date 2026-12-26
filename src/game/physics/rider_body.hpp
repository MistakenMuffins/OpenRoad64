// A rider's body: on his bike, thrown off it, on the ground. From the Rider in the decomp's
// src/physics/bike.h, without what is only for drawing. The functions are in rider_step.hpp and attack.hpp.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "game/core/enum_array.hpp"
#include "game/core/vec.hpp"
#include "game/physics/blame.hpp"
#include "game/physics/body.hpp"
#include "game/physics/ground.hpp"
#include "game/ride_buttons.hpp"

// Off the bike.
enum class RiderState : std::uint8_t { GROUND, AIR };

// Off the bike. The three SLIDING ones pick an animation.
enum class FallPose : std::uint8_t { FLYING, SLIDING_1, SLIDING_2, SLIDING_3, AT_REST };

enum class RiderEnd : std::uint8_t { FEET, HEAD };
constexpr std::size_t RIDER_END_COUNT = 2;

// What he fights with and the move he is making. A move is a windup, which may last as long as the button is held, and
// then the blow, which can hit something (blow_live) for a part of its time. See attack.hpp.
struct RiderAttack {
    AttackMove move = AttackMove::NONE;         // decides how hard it hits, and the direction
    AttackMove timing = AttackMove::PUNCH_TAP;  // whose times and reach count: the same, or the last one after NONE
    Weapon weapon = Weapon::NONE;               // the one in this move: a kick needs none
    Weapon selected = Weapon::NONE;             // the one for the next punch
    RideButtons button;                         // what they hold for it
    float damage = 0;                           // health, or seconds
    float push = 0;
    float side = 1;                             // -1: to the right

    bool attacking = false;
    bool can_attack = true;      // another move may begin
    bool blow_released = false;  // the arm comes down
    bool blow_live = false;      // and can hit now
    bool blow_done = false;      // it could
    bool has_hit = false;
    float timer = 0;      // seconds since it began
    float time = 0;       // how far the move is, 0 to 1
    float anim_time = 0;  // the same for its animation, which is slower after a hit
    float hold_from = 0;  // above 0: he holds his arm up since then
    float combo_window = 0.2f;  // seconds to let go for the short move
    bool shows_weapon = false;  // only for looks

    // The weapon, the fist or the foot, only while it can hit.
    Body body;
    bool is_placed = false;  // it has been moved since the move began
    Vec3f direction;         // of the blow
    float blow_speed = 30;   // metres a second, along it

    PowerUp power_up = PowerUp::NONE;
    float power_up_time = 0;  // seconds left
};

struct RiderBody {
    RiderId racer;  // whose it is
    SeatKind seat = SeatKind::SPORT;
    Blame blame;
    RiderState state = RiderState::AIR;
    RiderState new_state = RiderState::AIR;
    Body body;
    Vec3f ground_normal = {0, 0, 1};
    EnumArray<float, RiderEnd, RIDER_END_COUNT> depth;  // how deep in the ground; below 0: above it
    EnumArray<GroundPoint, RiderEnd, RIDER_END_COUNT> obj;
    bool off_world = false;  // no ground found

    float max_health = 0;
    float health = 0;
    bool on_bike = false;
    bool launch_me = false;  // he comes off his bike in this step
    bool lying = false;
    FallPose fall_pose = FallPose::FLYING;
    float daze_timer = 0;  // runs while he is stunned or blinded
    float blind_time = 0;  // how long that lasts
    float stun_time = 0;
    // The two riders nearest to him, for aiming; only those within some 16 metres are found.
    RiderId nearest;
    float nearest_distance = 0;
    RiderId next_nearest;
    float next_nearest_distance = 0;
    RiderAttack attack;
    Vec3f draw_pos;
};
