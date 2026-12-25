// What one has to know about a rider and the bike to draw them moving, as plain values: from the race
// on this PC, or for a rider of another player as they came over the network. Nothing here is changed
// by the drawing. Seconds unless it says otherwise.
#pragma once

#include <cstdint>

#include "game/physics/rider_body.hpp"  // SeatKind and FallPose

enum class Weapon : std::uint8_t {
    NONE, HANDS, SPIKED_CLUB, LEAD_PIPE, BASEBALL_BAT, BATON, HAMMER, POOL_CUE, PIPE_WRENCH, BANANA, CATTLE_PROD, TAZER, MACE_SPRAY,
    NUNCHAKU, CHAIN
};
constexpr int WEAPON_COUNT = 15;

// With _BACK for somebody on the side where the arm has to go across.
enum class AttackMove : std::uint8_t {
    NONE, PUNCH_TAP, BACKHAND_TAP, PUNCH, BACKHAND, KICK_TAP, KICK, WEAPON, WEAPON_BACK, WHEEL_JAM, NUNCHAKU, NUNCHAKU_BACK, CHAIN,
    CHAIN_BACK, TAUNT_1, TAUNT_2, TAUNT_3, TAUNT_4, CATTLE_PROD, CATTLE_PROD_BACK, TAZER, TAZER_BACK, MACE_SPRAY, MACE_SPRAY_BACK
};
constexpr int ATTACK_MOVE_COUNT = 24;

struct RiderLook {
    static constexpr int NO_FINISH_POSE = -1;

    SeatKind seat = SeatKind::SPORT;  // which animations: the bike decides

    // Riding
    float speed = 0;        // metres a second
    float wanted_lean = 0;  // Bike.desired_roll, in radians
    float stick_pitch = 0;  // 0 to 1
    float brake_time = 0;   // how long he has been doing it; 0: he isn't. The same for the next ones
    float wheelie_time = 0;
    float airborne_time = 0;
    float slide_time = 0;
    int slide_kind = 0;    // 0 or 1
    float start_time = 0;  // kick-starting the engine

    // Hit by a spray or stunned: the whole time, or 0, and how much of it has passed.
    float blind_time = 0;
    float stun_time = 0;
    float dazed_for = 0;

    // Attacking
    bool is_attacking = false;  // Rider.attack_time isn't 0
    AttackMove attack = AttackMove::NONE;
    float attack_side = 1;   // 1 or -1
    float attack_place = 0;  // in the animation, 0 to 1
    Weapon weapon = Weapon::NONE;
    bool shows_weapon = false;

    // After the finish
    float finish_time = 0;  // 0: not there yet
    int finish_pose = NO_FINISH_POSE;  // 0 to 5

    // Off the bike
    bool is_tumbling = false;
    float crash_time = 0;
    FallPose fall_pose = FallPose::FLYING;
};

struct WheelLook {
    float turn_speed = 0;         // radians a second
    float suspension_travel = 0;  // metres
};

struct BikeLook {
    float speed = 0;
    bool is_in_air = false;  // Bike.airborne_timer above 0 or hop_step not 0
    WheelLook rear;
    WheelLook front;
};
