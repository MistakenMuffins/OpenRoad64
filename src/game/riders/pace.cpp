#include "game/riders/pace.hpp"

#include <algorithm>
#include <cmath>

#include "game/core/numbers.hpp"
#include "game/physics/bike_parts.hpp"
#include "game/riders/cpu_drive.hpp"

namespace {

// How far they are ahead of the first player still in the race. What that player has ridden since leaving the path counts
// as progress. Nothing if it doesn't matter now.
std::optional<float> gapToLeadPlayer(const CpuRider& self, const Rider* player) {
    if (player == nullptr || player->machine.tumbling || self.rider.path.off_since >= 0) {
        return std::nullopt;
    }
    float gap = self.dist() - trackPosOf(self.ride.world, *player).dist;
    if (player->path.off_since >= 0) {
        gap -= player->machine.odometer - player->path.off_ridden;
    }
    return gap;
}

// From `gap` on it goes from 1 to `factor` over that range. Nothing before.
std::optional<float> aheadFactor(float ahead, float factor, float range, float gap) {
    ahead -= gap;
    if (ahead <= 0) {
        return std::nullopt;
    }
    const float blend = RR_clampF(ahead, 0, range) / range;
    return blend * factor + (1.0f - blend);
}

}  // namespace

float throttleShare(const CpuRider& self) { return isInHurry(self.rider.orders) ? 1.0f : self.pace.throttle * 0.25f + 0.75f; }

float RR_cpuAheadThrottle(const CpuRider& self) {
    const std::optional<float> gap = gapToLeadPlayer(self, self.find(self.cpu.lead_player));
    if (!gap || self.rider.machine.gear != self.rider.machine.params.max_gear) {
        return 1;
    }
    return aheadFactor(*gap, self.pace.ahead_throttle, self.pace.ahead_throttle_range, self.pace.ahead_throttle_gap).value_or(1.0f);
}

float RR_cpuAheadSpeed(const CpuRider& self) {
    const Rider* const player = self.find(self.cpu.lead_player);
    const std::optional<float> gap = gapToLeadPlayer(self, player);
    if (!gap) {
        return NO_SPEED_LIMIT;
    }
    const std::optional<float> factor = aheadFactor(*gap, self.pace.ahead_speed, self.pace.ahead_speed_range, self.pace.ahead_speed_gap);
    return factor ? RR_clampF(RR_racerForwardSpeed(*player) * *factor, self.ride.level().top_speed * 0.7f, NO_SPEED_LIMIT) : NO_SPEED_LIMIT;
}

float RR_cpuPackSpeed(const CpuRider& self) {
    constexpr float PACK_GAP_FACTOR = 0.45f;
    constexpr float AHEAD = 0.5f;  // seconds
    const World& world = self.ride.world;
    const PaceStyle& pace = self.pace;
    const std::size_t number = std::min(static_cast<std::size_t>(std::max(self.cpu.number, 0)), PaceStyle::PLACE_COUNT - 1);
    const float place = pace.pack_places[number];
    const Rider* const player = self.find(self.cpu.lead_player);
    const TrackPos* const front = firstInOrder(world);
    const Rider* const first = front != nullptr ? self.find(front->rider) : nullptr;
    if (pace.pack_length_min < 0 || place == 0 || self.rider.order == 0 || first == &self.rider || player == nullptr || first == nullptr) {
        return NO_SPEED_LIMIT;
    }
    const auto dist_soon = [&](const Rider& rider) { return trackPosOf(world, rider).dist + rider.machine.body.speed * AHEAD; };
    const float first_dist = dist_soon(*first);
    const float gap = first_dist - dist_soon(*player);
    const bool is_player_behind = gap > pace.pack_length_min * PACK_GAP_FACTOR;
    if (is_player_behind && first_dist - RR_clampF(gap, pace.pack_length_min, pace.pack_length_max) * place < dist_soon(self.rider)) {
        return self.ride.level().top_speed * 0.76f;
    }
    return NO_SPEED_LIMIT;
}

namespace {

// The most sideways acceleration that the grip and the slope of the road allow in a bend. `gravity` is what holds them
// on the road there.
float mostAcceleration(const Bike& bike, bool is_left, float gravity) {
    // 85 degrees in radians. But the two below are tangents: in the original, too, they believe that they can lean 56
    // degrees at most where the slope and the grip together allow more than 90, which is rare.
    constexpr float STEEPEST = 1.4835298f;
    float most = (bike.grip * bike.cos_bank_angle + bike.sin_bank_angle) / (bike.cos_bank_angle - bike.grip * bike.sin_bank_angle);
    if (bike.cos_bank_angle * most - bike.sin_bank_angle < 0) {
        most = static_cast<float>(RR_signI(bike.sin_bank_angle)) * STEEPEST;
    }
    float least = bike.sin_bank_angle - bike.grip * bike.cos_bank_angle;
    least /= bike.cos_bank_angle + bike.grip * bike.sin_bank_angle;
    if (bike.cos_bank_angle * least - bike.sin_bank_angle > 0) {
        least = static_cast<float>(RR_signI(bike.sin_bank_angle)) * STEEPEST;
    }
    if (most < least) {
        std::swap(least, most);
    }
    return std::fabs((is_left ? least : most) * gravity);
}

// How much speed has to go now for the first bend that is too tight: the one that they are in, or one of the next five
// pieces of the way.
float speedToLose(CpuRider& self) {
    constexpr float SLOW = 15.64605f;  // metres a second: how far it takes to brake down to that is how far they look
    constexpr int PIECES = 6;
    const TrackPath& path = self.ride.path;
    const Bike& bike = self.rider.machine;
    PathPos& pos = self.rider.path;
    const float weight = (bike.gravity_scale * 0.95f + 0.05f) * self.ride.tuning().gravity;
    const float front_grip = bike.wheel[WheelPlace::FRONT].grip_friction;
    const float grip = RR_minF(front_grip, bike.wheel[WheelPlace::REAR].grip_friction);
    const float speed = bike.body.speed;
    const float look_time = (speed - SLOW) / (weight * grip * self.drive.brake_grip);
    const float look_dist = look_time * (speed + SLOW) * 0.5f;
    Vec2f from = RR_vec3ToVec2(bike.body.pos);
    float dist = 0;
    // -1 is where they are, 0 the sharpest point of the same piece.
    for (int i = -1; i < PIECES; i++) {
        if (pos.seg + i == path.segCount() - 1) {
            pos.at_end = pos.at_end || i <= 0;
            break;
        }
        const PathSeg& seg = path.segs[static_cast<std::size_t>(i > 0 ? pos.seg + i : pos.seg)];
        float radius = 0;
        if (i < 0) {
            radius = std::fabs(RR_bezier2Radius(seg.curve, pos.t));
        } else {
            if (i == 0 && seg.bend_t < pos.t) {
                continue;
            }
            radius = std::fabs(seg.radius);
            dist += RR_vec2Distance(seg.mid, from);
            from = seg.mid;
        }
        if (look_dist < dist) {
            break;
        }
        if (self.cpu.easy_radius < radius || radius <= 0.01f) {
            continue;
        }
        const float gravity = weight * seg.slope_cos;
        const float most = mostAcceleration(bike, seg.radius > 0, gravity);
        const float excess = speed * speed / radius - most;
        if (!(excess > 0)) {
            continue;
        }
        // The root of the difference of the squares: more than the difference of the speeds, so they brake with a margin.
        const float to_lose = std::sqrt(radius * excess);
        const float brake_time = to_lose / (gravity * front_grip * self.drive.brake_grip);
        if (dist < brake_time * (2.0f * speed - to_lose) * 0.5f) {
            return to_lose;
        }
    }
    return 0;
}

bool canBrake(const CpuRider& self) {
    const Bike& bike = self.rider.machine;
    const BikeWheel& front = bike.wheel[WheelPlace::FRONT];
    return front.state != WheelState::SLIDING && self.drive.front_slip_limit * front.max_sin_slip_angle > bike.sin_slip_angle;
}

// Without letting go of it at once, which would brake the rear wheel too hard.
float easedThrottle(const Bike& bike) { return RR_clampF(bike.rpm - 5000.0f, 1000.0f, bike.params.max_rpm); }

// `keeps_pace`: they wait for the first player and keep to their place in the pack.
void setThrottle(CpuRider& self, RideButtons& held, float& throttle, bool keeps_pace) {
    const Bike& bike = self.rider.machine;
    const CpuState& cpu = self.cpu;
    const BikeWheel& rear = bike.wheel[WheelPlace::REAR];
    const float max_rpm = bike.params.max_rpm;
    if (self.rider.path.off_since >= 0) {
        throttle = max_rpm;
        return;
    }
    const float to_lose = self.rider.path.at_end ? 0 : speedToLose(self);
    const float speed = bike.body.speed;
    const float safe_lean = RR_clampF(bike.safe_angle, 0.3926991f, 2.8274333f);  // 22.5 and 162 degrees
    const bool is_too_fast = !((!keeps_pace || (speed <= RR_cpuAheadSpeed(self) && speed <= RR_cpuPackSpeed(self))) && to_lose <= 0);
    const bool has_grip = self.drive.rear_slip_limit * rear.max_sin_slip_angle > bike.sin_slip_angle && cpu.slip_time <= 0;
    const bool is_lean_safe = cpu.wanted_lean <= bike.safe_center + safe_lean && bike.safe_center - safe_lean <= cpu.wanted_lean;
    if (!is_too_fast && has_grip && is_lean_safe) {
        throttle = max_rpm * throttleShare(self) * (keeps_pace ? RR_cpuAheadThrottle(self) : 1.0f);
    } else {
        throttle = easedThrottle(bike);
    }
    constexpr float WORTH_BRAKING = 0.03f;  // of their speed
    if (speed * WORTH_BRAKING < to_lose && canBrake(self)) {
        held.set(RideButton::BRAKE, true);
    }
}

// How fast the engine turns in this gear when the rear wheel rolls at that speed.
float rpmAtSpeed(const Bike& bike, float speed) {
    return speed / (bike.wheel[WheelPlace::REAR].radius * bike.speed_scale) * bike.params.reduction * bike.params.gear_ratio[bike.gear] / RPM_TO_RADIANS;
}

// The engine pulls below the speed that it is set to and brakes above it, so near `most` it is set to just that.
void keepBelow(const CpuRider& self, RideButtons& held, float& throttle, float most) {
    constexpr float FULL_BELOW = 1;      // metres a second: so much slower they may open it all the way
    constexpr float BRAKE_FROM = 1.05f;  // times `most`, and a little more for the slowest
    constexpr float BRAKE_MARGIN = 0.25f;
    const Bike& bike = self.rider.machine;
    const float speed = bike.body.speed;
    const float rpm = RR_minF(rpmAtSpeed(bike, most), throttle);
    const float wanted = rpm + (throttle - rpm) * RR_clampF((most - speed) / FULL_BELOW, 0, 1);
    // The engine only gets a part of the way there in each step, see RR_bikeApplyControls. Without a thought for that they would always
    // be too late, and go faster and slower by turns.
    const float part = self.ride.handling.throttle;
    throttle = RR_clampF((wanted - bike.desired_rpm * (1 - part)) / part, 0, throttle);
    if (speed > most * BRAKE_FROM + BRAKE_MARGIN) {
        throttle = RR_minF(throttle, easedThrottle(bike));
        if (canBrake(self) && !self.rider.orders.kept_off.has(RideButton::BRAKE)) {
            held.set(RideButton::BRAKE, true);
        }
    }
}

}  // namespace

void RR_cpuSetThrottle(CpuRider& self, RideButtons& held, float& throttle) { setThrottle(self, held, throttle, !isInHurry(self.rider.orders)); }

void followSpeedOrders(CpuRider& self, RideButtons& held, float& throttle, bool rides_freely) {
    const RiderOrders& orders = self.rider.orders;
    if (rides_freely && orders.speed > 0) {
        held.set(RideButton::BRAKE, false);
        setThrottle(self, held, throttle, false);
        keepBelow(self, held, throttle, orders.speed);
    }
    if (self.most_speed > 0) {
        keepBelow(self, held, throttle, self.most_speed);
    }
    if (orders.most_speed > 0) {
        keepBelow(self, held, throttle, orders.most_speed);
    }
}
