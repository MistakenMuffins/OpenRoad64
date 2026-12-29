#include "game/riders/way_turn.hpp"

#include <cmath>

#include "game/core/angles.hpp"
#include "game/core/numbers.hpp"
#include "game/riders/clear_line.hpp"
#include "game/things/seats.hpp"

namespace {

constexpr float SWING_SPEED = 5.5f;  // metres a second
constexpr float SLOW = 7.5f;         // from there on they may lean over
constexpr float ACROSS = 2 * TIGHTEST_CURVE;

// Whether nobody gets there before they are round. The longer they wait, the smaller the gap that they take.
bool isGap(const CpuRider& self, const RoadAhead& road, float side) {
    constexpr float SWING_SECONDS = 5.5f;
    constexpr float PATIENT = 9, HASTY = 16;  // seconds
    const World& world = self.ride.world;
    const float waited = self.rider.orders.task_state.turn_time;
    const float needed = SWING_SECONDS * (1 - RR_clampF((waited - PATIENT) / (HASTY - PATIENT), 0, 1));
    const Vec3f own = self.rider.machine.body.pos;
    const RoadSpot& here = road.here();
    const float own_side = here.offsetOf(RR_vec3ToVec2(own));
    const auto is_in_way = [&](const Vec3f& pos, const Vec3f& vel, float half_length) {
        constexpr float ZONE = 11;  // metres along the road that the turn takes, to both sides of where it begins
        const Vec2f place = RR_vec3ToVec2(pos);
        if (RR_vec2Distance(place, RR_vec3ToVec2(own)) > 300 || std::fabs(pos.z - own.z) > 25) {
            return false;
        }
        const float along = here.alongOf(place);
        const float speed = RR_vec2Dot(RR_vec3ToVec2(vel), here.along);
        const float left = std::fabs(along) - ZONE - half_length;
        if (left < 0) {
            // Beside them: only in the half circle that they need.
            const float away = (here.offsetOf(place) - own_side) * side;
            return away > -0.5f && away < ACROSS + 1 && along > -2 - half_length;
        }
        constexpr float WALKS = 9;  // so slow ones, who maybe want to turn round as well, go round them
        const float closing = along > 0 ? -speed : speed;
        return closing > WALKS && left < closing * needed;
    };
    if (needed <= 0) {
        return true;
    }
    for (const auto [id, rider] : world.riders) {
        if (isOutside(rider) && &rider != &self.rider && is_in_way(rider.machine.body.pos, rider.machine.body.vel, 1.2f)) {
            return false;
        }
    }
    for (const auto [id, vehicle] : world.vehicles) {
        if (vehicle.is_driving && is_in_way(vehicle.body.pos, vehicle.body.vel, vehicle.length * 0.5f)) {
            return false;
        }
    }
    return true;
}

// Whether the half circle that they would ride is free of walls, trees, water and holes.
bool hasRoom(const CpuRider& self, float side) {
    constexpr int PIECES = 5;
    const Body& body = self.rider.machine.body;
    Vec2f along = RR_vec3ToVec2(self.rider.machine.forward_axis);
    RR_vec2Normalize(along);
    const Vec2f to_side = {along.y * side, -along.x * side};
    Vec3f from = body.pos;
    for (int i = 1; i <= PIECES; i++) {
        const float angle = PI * static_cast<float>(i) / PIECES;
        const float ahead = TIGHTEST_CURVE * consoleSin(angle) + 1.5f;  // until the bike leans
        const float beside = TIGHTEST_CURVE * (1 - consoleCos(angle));
        const Vec2f to = {body.pos.x + along.x * ahead + to_side.x * beside, body.pos.y + along.y * ahead + to_side.y * beside};
        if (!isClearLine(self.ride, from, to)) {
            return false;
        }
        from = {to.x, to.y, from.z};
    }
    return true;
}

RideControls waitForGap(CpuRider& self) {
    constexpr float LONGEST = 18;  // seconds
    TaskState& state = self.rider.orders.task_state;
    // As they look now, not as they want to.
    const bool looks_back = headingAlong(self.rider, RoadAhead(self.ride.path, placeOf(self.rider), false, 0).here().along) < 0;
    const RoadAhead road = lookAhead(self, looks_back);
    const RoadSpot& here = road.here();
    const float own = here.offsetOf(RR_vec3ToVec2(self.rider.machine.body.pos));
    if (state.turn_side == 0) {
        state.turn_side = own >= -1 ? -1 : 1;  // to the side where more of the road is
    }
    const auto side = static_cast<float>(state.turn_side);
    const float edge = side < 0 ? here.right : here.left;
    const float shoulder = side < 0 ? here.right_side : here.left_side;
    const float other_half = side < 0 ? here.left + here.left_side : here.right + here.right_side;
    // Onto the shoulder only if the road alone is too narrow.
    const float missing = ACROSS + 1 - (edge - 0.7f) - other_half;
    const float at_edge = edge - 0.7f + RR_clampF(missing, 0, shoulder);
    const float speed = self.rider.machine.body.speed;
    const bool is_ready = speed < SLOW && std::fabs(headingAlong(self.rider, here.along)) > 0.9f;
    const bool has_width = own * -side + other_half > ACROSS + 0.5f || own * -side > at_edge - 1;
    if (state.turn_time > LONGEST) {
        // Between the rails of a long bridge, for example. At this speed they mostly get round along the rail.
        state.turn = TurnStage::SWINGS;
        state.turn_time = 0;
        return rideCircle(self, side, SWING_SPEED);
    }
    bool is_waiting = false;
    if (is_ready && has_width && hasRoom(self, side)) {
        if (isGap(self, road, side)) {
            state.turn = TurnStage::SWINGS;
            state.turn_time = 0;
            return rideCircle(self, side, SWING_SPEED);
        }
        is_waiting = true;
    }
    if (is_waiting) {
        return standStill(self);
    }
    return rideAlong(self, road, {.offset = at_edge * -side, .speed = SWING_SPEED, .goes_for = {}});
}

}  // namespace

std::optional<RideControls> turnTo(CpuRider& self, bool is_backward) {
    constexpr float LOOKS_AWAY = -0.1f;  // cosines of the angle to the way
    constexpr float LOOKS_ALONG = 0.6f;
    constexpr float LONGEST_SWING = 12;  // seconds
    TaskState& state = self.rider.orders.task_state;
    const float looks = headingAlong(self.rider, RoadAhead(self.ride.path, placeOf(self.rider), is_backward, 0).here().along);
    const auto begin = [&](TurnStage stage) {
        state.turn = stage;
        state.turn_time = 0;
        state.turn_side = 0;
    };
    if (state.turn == TurnStage::NONE && looks < LOOKS_AWAY) {
        begin(TurnStage::WAITS);
    } else if (state.turn != TurnStage::NONE && looks > LOOKS_ALONG) {
        begin(TurnStage::NONE);
    }
    if (state.turn == TurnStage::NONE) {
        return std::nullopt;
    }
    state.turn_time += self.ride.length.seconds;
    if (state.turn == TurnStage::WAITS) {
        return waitForGap(self);
    }
    if (state.turn_time > LONGEST_SWING) {
        begin(TurnStage::WAITS);
    }
    return rideCircle(self, static_cast<float>(state.turn_side), SWING_SPEED);
}
