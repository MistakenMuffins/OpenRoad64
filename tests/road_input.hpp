// A player's hands for tests: they follow the road, `offset` metres right of its middle, and brake before bends. The
// computer's riders have their own way to ride, see game/riders.
#pragma once

#include <algorithm>
#include <cmath>

#include "game/core/angles.hpp"
#include "game/core/numbers.hpp"
#include "game/race/racer_info.hpp"
#include "game/race/track_path.hpp"
#include "game/world.hpp"

// The sharpest bend of the riders' line in the next `dist` metres: 1 / radius.
inline float sharpestBend(const TrackPath& path, int seg, float dist) {
    float sharpest = 0;
    for (; seg < path.segCount() && dist > 0; seg++) {
        const PathSeg& piece = path.segs[static_cast<std::size_t>(seg)];
        if (piece.radius != 0) {
            sharpest = std::max(sharpest, 1 / std::fabs(piece.radius));
        }
        dist -= RR_vec2Distance(piece.curve.a, piece.curve.b);
    }
    return sharpest;
}

inline RiderInput roadInput(const World& world, const Rider& rider, float offset) {
    constexpr float FULL_STICK = 80;
    constexpr float STICK_FOR_ANGLE = 250;
    constexpr float AIM_AHEAD = 0.7f;    // seconds
    constexpr float LEAST_AHEAD = 8;     // metres
    constexpr float GRIP = 0.9f;         // of its weight, that a bend may cost
    constexpr float BRAKE_AHEAD = 2;     // seconds
    RiderInput input;
    const TrackKind* const track = world.content.tracks.find(world.track);
    if (track == nullptr || !track->path || track->path->segs.empty()) {
        return input;
    }
    const TrackPath& path = *track->path;
    const Body& body = rider.machine.body;
    // The road's middle a little further on, and from there to the side.
    const float ahead = std::max(body.speed * AIM_AHEAD, LEAST_AHEAD);
    int node = 0;
    float t = 0;
    RR_racerInfoPlaceAt(path, rider.info.t * rider.info.node_length + ahead, rider.info, node, t);
    const Bezier2 curve = path.nodeCurve(node);
    const Vec2f middle = RR_bezier2Point(curve, t);
    const Vec2f along = RR_bezier2Tangent(curve, t);
    const Vec2f way = {middle.x + along.y * offset - body.pos.x, middle.y - along.x * offset - body.pos.y};
    const float turn = RR_angleDiff(RR_angleWrap(RR_atan2Fast(way.y, way.x)), body.euler.z);
    input.steer = static_cast<std::int8_t>(RR_clampF(-turn * STICK_FOR_ANGLE, -FULL_STICK, FULL_STICK));
    const float bend = sharpestBend(path, rider.path.seg, body.speed * BRAKE_AHEAD);
    const float most_speed_sq = GRIP * world.content.ride_tuning.gravity / std::max(bend, 0.001f);
    const float speed_sq = body.speed * body.speed;
    input.throttle = speed_sq < most_speed_sq ? 255 : 0;
    input.buttons.set(RideButton::BRAKE, speed_sq > most_speed_sq * 1.3f);
    return input;
}
