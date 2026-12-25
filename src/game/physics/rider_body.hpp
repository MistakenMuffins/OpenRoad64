// A rider's body: on his bike, thrown off it, on the ground. From the Rider in the decomp's
// src/physics/bike.h, without what belongs to attacks and drawing. The functions of rider.c go here.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "game/core/enum_array.hpp"
#include "game/core/vec.hpp"
#include "game/physics/blame.hpp"
#include "game/physics/body.hpp"
#include "game/physics/ground.hpp"

// How he sits.
enum class SeatKind : std::uint8_t { SPORT, CRUISER };

// Off the bike.
enum class RiderState : std::uint8_t { GROUND, AIR };

// Off the bike. The three SLIDING ones pick an animation.
enum class FallPose : std::uint8_t { FLYING, SLIDING_1, SLIDING_2, SLIDING_3, AT_REST };

enum class RiderEnd : std::uint8_t { FEET, HEAD };
constexpr std::size_t RIDER_END_COUNT = 2;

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
    Vec3f draw_pos;
};
