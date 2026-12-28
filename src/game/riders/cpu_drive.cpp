#include "game/riders/cpu_drive.hpp"

#include <cmath>

#include "game/core/angles.hpp"
#include "game/core/numbers.hpp"
#include "game/physics/bike_contacts.hpp"
#include "game/physics/bike_parts.hpp"
#include "game/race/approach.hpp"
#include "game/riders/cpu_attack.hpp"
#include "game/riders/lane.hpp"
#include "game/riders/pace.hpp"
#include "game/riders/tasks.hpp"
#include "game/riders/way.hpp"

float RR_racerForwardSpeed(const Rider& rider) { return RR_vec3Dot(rider.machine.forward_axis, rider.machine.body.vel); }

void RR_racerSmoothReset(CpuState& cpu) {
    cpu.smooth_speed = 0;
    cpu.smooth_accel = {};
}

void RR_racerSmoothUpdate(const Ride& ride, Rider& rider) {
    constexpr float SPEED_SECONDS = 2;
    constexpr float ACCEL_SECONDS = 0.3f;
    CpuState& cpu = rider.cpu;
    const auto smooth = [&](float old, float now, float seconds) {
        const float steps = RR_clampF(seconds * ride.length.rate, 1, 10000);
        return (steps - 1.0f) * old / steps + now / steps;
    };
    cpu.smooth_speed = smooth(cpu.smooth_speed, RR_racerForwardSpeed(rider), SPEED_SECONDS);
    cpu.smooth_accel.x = smooth(cpu.smooth_accel.x, rider.machine.body.accel.x, ACCEL_SECONDS);
    cpu.smooth_accel.y = smooth(cpu.smooth_accel.y, rider.machine.body.accel.y, ACCEL_SECONDS);
}

Vec2f RR_racerPredictPos(const Rider& rider, float seconds) {
    const Body& body = rider.machine.body;
    const Vec2f& accel = rider.cpu.smooth_accel;
    // In the original, too, the acceleration counts with the time instead of its square. With the 0.24 seconds that it is
    // used for, that makes 4 times as much: they look a little too far into bends while they turn or brake.
    return {body.pos.x + seconds * body.vel.x + seconds * accel.x * 0.5f, body.pos.y + seconds * body.vel.y + seconds * accel.y * 0.5f};
}

bool RR_cpuIsStuck(CpuRider& self) {
    constexpr float SLOW = 11.17575f;  // metres a second
    constexpr int CHECKS = 3;
    CpuState& cpu = self.cpu;
    // Whoever has to ride slowly isn't stuck as long as they do.
    const RiderOrders& orders = self.rider.orders;
    const float ordered = orders.speed > 0 && orders.most_speed > 0 ? RR_minF(orders.speed, orders.most_speed) : orders.speed + orders.most_speed;
    const float slow = ordered > 0 ? RR_minF(ordered * 0.5f, SLOW) : SLOW;
    // In the original, too, this offset is from the middle of the road, and the edges are from the riders' line.
    const float offset = self.rider.path.road_offset;
    if (cpu.left_shoulder < offset && offset < cpu.right_shoulder) {
        return false;
    }
    cpu.stuck_checks = cpu.smooth_speed < slow ? cpu.stuck_checks + 1 : 0;
    if (cpu.stuck_checks < CHECKS) {
        return false;
    }
    cpu.stuck_checks = 0;
    return true;
}

namespace {

// Whether they are on the path, or were found there again. False: nothing happens in this step.
bool findPlace(CpuRider& self) {
    Ride& ride = self.ride;
    Rider& rider = self.rider;
    PathPos& path = rider.path;
    const Vec2f pos = RR_vec3ToVec2(rider.body.body.pos);
    if (path.off_since < 0) {
        int seg = path.seg;
        float offset = 0;
        float t = 0;
        if (!crossPath(ride, rider, pos, seg, offset, t, path.normal) || !RR_racerTrackUpdate(ride, rider)) {
            RR_racerLeavePath(ride.world, rider);
            return false;
        }
        path.seg = seg;
        path.offset = offset;
        path.t = t;
        return true;
    }
    if (!searchesNow(ride.world, rider.machine.racer)) {
        return false;
    }
    int seg = RR_racerFindNode(ride, rider);
    if (seg == -1) {
        return true;  // full throttle, as if they were still where they left it
    }
    path.normal = RR_vec3ToVec2(rider.machine.level_side);
    if (!crossPath(ride, rider, pos, seg, path.offset, path.t, path.normal) || !RR_racerTrackUpdate(ride, rider)) {
        return false;
    }
    path.seg = seg;
    path.off_since = -1;
    return true;
}

// How far to lean: for the bend where they will be in a moment, and like a damped spring towards the wanted offset.
float wantedLean(CpuRider& self, const Bezier2& curve_ahead, float t_ahead) {
    constexpr float BEND_SHARE = 1.2f;
    const Bike& bike = self.rider.machine;
    const Body& body = bike.body;
    const PathPos& path = self.rider.path;
    const float mass = body.params.mass;
    const float radius = -RR_bezier2Radius(curve_ahead, t_ahead);
    const float error = RR_clampF(path.offset - self.cpu.wanted_offset, -self.drive.max_error, self.drive.max_error);
    float bend_force = radius != 0 ? mass * body.speed * body.speed / radius : 0.0f;
    bend_force *= BEND_SHARE;
    const float stiffness = self.cpu.steer_stiffness;
    const float side_speed = body.vel.x * path.normal.x + body.vel.y * path.normal.y;
    const float side_force = -stiffness * -error - 2.0f * std::sqrt(stiffness * mass) * side_speed;
    const float weight = mass * (bike.gravity_scale * 0.95f + 0.05f) * self.ride.tuning().gravity;
    const float lean = consoleAtan((bend_force - side_force) / weight);
    return RR_clampF(lean, -bike.safe_angle + bike.safe_center, bike.safe_angle + bike.safe_center);
}

}  // namespace

float easeOff(CpuRider& self, float lean) {
    const Bike& bike = self.rider.machine;
    const auto is_slipping = [&](WheelPlace place, float limit) {
        const BikeWheel& wheel = bike.wheel[place];
        return wheel.state == WheelState::SLIDING || limit * wheel.max_sin_slip_angle < bike.sin_slip_angle;
    };
    float& slip_time = self.cpu.slip_time;
    if (!is_slipping(WheelPlace::REAR, self.drive.rear_slip_limit) || !is_slipping(WheelPlace::FRONT, self.drive.front_slip_limit)) {
        slip_time = 0;
        return lean;
    }
    slip_time += self.ride.length.seconds;
    return lean < 0 ? RR_clampF(lean + slip_time, -PI, 0) : RR_clampF(lean - slip_time, 0, PI);
}

std::optional<RideControls> planRide(CpuRider& self) {
    constexpr float LOOK_AHEAD = 0.24f;       // seconds
    constexpr std::uint32_t STUCK_STEPS = 64;  // as in the original, however long a step is
    Ride& ride = self.ride;
    World& world = ride.world;
    Rider& rider = self.rider;
    CpuState& cpu = self.cpu;
    Bike& bike = rider.machine;
    PathPos& path = rider.path;
    RR_racerSmoothUpdate(ride, rider);
    if (world.race.clock > cpu.cruise_time) {
        chooseCruiseOffset(self);
    }
    // Each in a step of their own. A crash is what puts them back on the road.
    if (world.phase_steps % STUCK_STEPS == bike.racer.index * 2 % STUCK_STEPS && !bike.tumbling && RR_cpuIsStuck(self)) {
        RR_racerCrashCount(ride, bike);
        RR_bikeCrash(ride, bike);
    }
    if (!findPlace(self)) {
        return std::nullopt;
    }
    int seg_ahead = path.seg;
    float offset_ahead = 0;
    float t_ahead = 0;
    const Vec2f pos_ahead = RR_racerPredictPos(rider, LOOK_AHEAD);
    if (!crossPath(ride, rider, pos_ahead, seg_ahead, offset_ahead, t_ahead, path.normal_ahead)) {
        RR_racerLeavePath(world, rider);
        return std::nullopt;
    }
    RR_cpuPickOffset(self);
    const std::optional<ApproachPlace> approach = seg_ahead == 0 ? approachAt(ride, rider, pos_ahead) : std::nullopt;
    const float lean = approach ? wantedLean(self, approach->curve, approach->t) : wantedLean(self, ride.path.segs[static_cast<std::size_t>(seg_ahead)].curve, t_ahead);
    cpu.wanted_lean = easeOff(self, lean);
    cpu.lead_player = world.race.order[static_cast<std::size_t>(world.race.leader)].rider;
    RideControls controls;
    controls.steer.x = cpu.wanted_lean;
    RR_cpuSetThrottle(self, controls.held, controls.throttle);
    return controls;
}

void carryOut(CpuRider& self, RideControls controls) {
    CpuState& cpu = self.cpu;
    controls.held = controls.held ^ cpu.flip_buttons;
    cpu.flip_buttons = {};
    const bool brakes = controls.held.has(RideButton::BRAKE);
    controls.held = withOrders(self.ride.world, self.rider, controls.held);
    if (!brakes && controls.held.has(RideButton::BRAKE)) {
        controls.throttle = IDLE_RPM;  // or the rear wheel would spin
    }
    controls.changed = controls.held & (controls.held ^ cpu.held_buttons);
    cpu.held_buttons = controls.held;
    applyControls(self.ride, self.rider, controls);
}

void RR_cpuDrive(CpuRider& self) {
    self.cpu.wants.is_known = false;
    std::optional<RideControls> controls = hasOwnWay(self.rider.orders) ? planTask(self) : std::nullopt;
    const bool rides_freely = !controls;
    controls = controls ? controls : planRide(self);
    if (controls) {
        RR_cpuAttack(self, controls->held);
        if (rides_freely) {
            CpuWants& wants = self.cpu.wants;
            wants.is_known = true;
            wants.throttle = controls->throttle;
            wants.buttons = controls->held ^ self.cpu.flip_buttons;
        }
        followSpeedOrders(self, controls->held, controls->throttle, rides_freely);
        carryOut(self, *controls);
    }
}

void followControls(CpuRider& self) {
    Ride& ride = self.ride;
    Rider& rider = self.rider;
    CpuState& cpu = self.cpu;
    const RiderOrders& orders = rider.orders;
    RR_racerSmoothUpdate(ride, rider);
    if (ridesBackward(orders)) {
        updatePlace(ride, rider);  // the other one only finds those who ride forward
    } else {
        RR_racerFollowPath(ride, rider);
    }
    rider.buttons_before = cpu.held_buttons;
    const RideButtons buttons = withOrders(ride.world, rider, {});
    RideControls controls = RR_racerPlayerControls(rider, {.steer = orders.steer, .pitch = orders.pitch, .throttle = orders.throttle, .buttons = buttons});
    followSpeedOrders(self, controls.held, controls.throttle, false);
    applyControls(ride, rider, controls);
    // From here they can go on by themselves at any time, as after takeOver().
    cpu.held_buttons = buttons;
    cpu.flip_buttons = {};
    cpu.start_offset = rider.path.offset;
    cpu.slip_time = 0;
    cpu.stuck_checks = 0;
    cpu.wants.is_known = false;
}

void RR_racerRunControls(Ride& ride, Rider& rider) {
    RideControls controls;
    filterControls(ride, rider, controls);
    RR_bikeApplyControls(ride, rider, controls);
}
