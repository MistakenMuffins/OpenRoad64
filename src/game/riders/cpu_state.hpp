// What a rider of the computer has in mind. Plain data in Rider. From CpuState in the decomp's src/ai/racer.h and the
// tables by racer in its racer.c and cpu.c. All offsets are metres to the right of the riders' line (TrackPath::segs).
#pragma once

#include <cstdint>
#include <vector>

#include "core/text_id.hpp"
#include "game/core/vec.hpp"
#include "game/physics/weapon.hpp"
#include "game/ride_buttons.hpp"
#include "game/rider_id.hpp"

// Who somebody is. Empty names mean those of PLAYER_PROFILE.
struct RiderCharacter {
    TextId profile;  // "base:rider_level_1_thrashers_1"
    TextId drive;    // the three styles: from the profile, but a mod can give somebody others
    TextId fight;
    TextId pace;
};

// What they think about another rider.
struct CpuDecision {
    RiderId other;
    bool wants_hit = false;
    float next_time = 0;  // on RaceState::time: when they think about it again
};

// What they decided in the last step, before a mod's orders changed it: for scripts, which look at it between two steps.
struct CpuWants {
    bool is_known = false;  // false: they didn't ride by themselves then
    float offset = 0;       // where they would ride with nothing in the way: metres to the right of the middle of the road, unlike wanted_offset
    float throttle = 0;     // as in RideControls
    RideButtons buttons;
};

struct CpuState {
    bool is_ready = false;  // false: the computer doesn't ride for them, or has only just begun to
    int number = 0;         // of the computer's riders, from 0: their place in the pack

    float smooth_speed = 0;  // forwards, over the last 2 seconds
    Vec2f smooth_accel;      // over the last 0.3
    int stuck_checks = 0;    // how often they were found slow beside the road

    float start_offset = 0;   // on the grid
    float cruise_offset = 0;  // where they ride when nothing else matters
    float cruise_time = 0;    // on the race's clock: when they choose the next one
    float easy_radius = 0;    // bends wider than this can be taken at top speed
    float steer_stiffness = 0;  // DriveStyle::steer_stiffness, more when dodging
    float wanted_offset = 0;
    float wanted_lean = 0;    // radians; below 0: to the left
    float slip_time = 0;      // for how long both wheels have been short of grip
    float left_edge = 0;      // of the road, and of its shoulders
    float left_shoulder = 0;
    float right_edge = 0;
    float right_shoulder = 0;
    std::uint32_t next_obstacle = 0;  // the first in TrackPath::obstacles that they haven't passed
    RiderId lead_player;      // the first player still in the race

    // Fighting, see cpu_attack.hpp. Two of the times are on RaceState::time, the others on RaceState::clock.
    RiderId main_target;
    RiderId near_target;
    float target_time = 0;  // on RaceState::time: when they look for others to go after
    std::vector<CpuDecision> decisions;            // only about those whom they have thought about
    AttackMove next_attack = AttackMove::NONE;     // that they will strike with; NONE: they choose one
    float attack_time = 0;                         // not before this
    float taunt_time = 0;                          // below 0: not until something happens
    float win_taunt_time = -1;                     // the same after knocking somebody out

    RideButtons held_buttons;  // in the last step
    RideButtons flip_buttons;  // to be flipped once
    CpuWants wants;
};
