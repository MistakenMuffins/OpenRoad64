#include "game/physics/bike_controls.hpp"

#include <algorithm>
#include <cmath>

#include "game/core/angles.hpp"
#include "game/core/numbers.hpp"
#include "game/physics/attack.hpp"
#include "game/physics/bike_parts.hpp"
#include "game/physics/weapons.hpp"
#include "game/riders/cpu_rider.hpp"

namespace {

constexpr RideButtons WEAPON_BUTTONS = {RideButton::NEXT_WEAPON, RideButton::PUNCH, RideButton::BACKHAND, RideButton::KICK};
constexpr RideButtons WEAPON_AND_TAUNT = {RideButton::NEXT_WEAPON, RideButton::PUNCH, RideButton::BACKHAND, RideButton::KICK, RideButton::TAUNT};

constexpr float STICK_DEAD = 5;   // up to here it counts as let go
constexpr float STICK_FULL = 50;  // beyond that; it is full from here on

// From -STICK_FULL to STICK_FULL.
float stickBeyondDead(std::int8_t stick) {
    const auto place = static_cast<float>(stick);
    float beyond = 0;
    if (STICK_DEAD < place) {
        beyond = place - STICK_DEAD;
    } else if (place < -STICK_DEAD) {
        beyond = place + STICK_DEAD;
    }
    return RR_clampF(beyond, -STICK_FULL, STICK_FULL);
}

// The rpm that the engine would have in another gear.
float rpmInGear(const Bike& bike, int gear) { return bike.rpm * bike.params.gear_ratio[gear] / bike.params.gear_ratio[bike.gear]; }

// Critically damped: as fast as it gets there without swinging. `inertia` is that of the body about the same axis.
float springTorque(float spring, float inertia, float angle, float spin) {
    const float damping = 2 * std::sqrt(spring * inertia);
    return -spring * angle - damping * spin;
}

void addTorque(Body& body, const Vec3f& axis, float torque) { body.torque = RR_vec3Add(body.torque, RR_vec3Scale(axis, torque)); }

// In the air: to where the stick points, and upright.
void turnInAir(Bike& bike, const Vec3f& steer) {
    Body& body = bike.body;
    const BikeParams& params = bike.params;
    const Vec3f& inertia = body.params.inertia;
    addTorque(body, body.axes.y, springTorque(params.air_pitch_spring, inertia.y, body.euler.y - steer.y, RR_vec3Dot(body.ang_vel, body.axes.y)));
    const float way = RR_angleWrap(RR_atan2Fast(body.vel.y, body.vel.x));
    body.torque.z += springTorque(params.air_yaw_spring, inertia.z, RR_angleDiff(body.euler.z, way + steer.z), body.ang_vel.z);
    bike.desired_roll = 0;
    addTorque(body, body.axes.x, springTorque(params.air_roll_spring, inertia.x, body.euler.x - bike.desired_roll, RR_vec3Dot(body.ang_vel, body.axes.x)));
}

float leanSpring(BikeState state) {
    switch (state) {
        case BikeState::STOPPED:
        case BikeState::RIDING: return 3600;
        case BikeState::REAR_SLIDE:
        case BikeState::FRONT_SLIDE:
        case BikeState::BURNOUT:
        case BikeState::WHEELIE:
        case BikeState::STOPPIE: return 1800;
        case BikeState::SLIDING: return 900;
        default: return 0;
    }
}

// Leans the bike to desired_roll. The wheels stay where they are: the body goes to the side as it leans.
void lean(const Ride& ride, Rider& rider) {
    constexpr float SLOW = 2;
    constexpr float SLOW_EXTRA = 500;
    constexpr float SCALE = 1.2005999f;
    constexpr float DAZED = 0.25f;
    Bike& bike = rider.machine;
    Body& body = bike.body;
    const LevelTuning& level = ride.level();
    float spring = leanSpring(bike.state);
    if (body.speed <= SLOW) {
        spring += SLOW_EXTRA;
    }
    spring *= SCALE;
    spring *= level.lean_spring_air + (1 - level.lean_spring_air) * bike.lean_spring_fract;
    spring *= level.lean_spring_scale;
    if (rider.body.blind_time > 0 || rider.body.stun_time > 0) {
        spring *= DAZED;
    }
    const float inertia = body.params.inertia.x;
    const float roll_spin = RR_vec3Dot(body.ang_vel, body.axes.x);
    const Vec3f torque = RR_vec3Scale(body.axes.x, springTorque(spring, inertia, body.euler.x - bike.desired_roll, roll_spin));
    body.torque = RR_vec3Add(body.torque, torque);
    const Vec3f force = RR_vec3Cross(RR_vec3Scale(torque, bike.params.cg_height * (body.params.mass / inertia)), body.axes.z);
    body.force = RR_vec3Add(body.force, RR_vec3Scale(bike.side_axis, RR_vec3Dot(force, bike.side_axis)));
}

void updateWheelie(Ride& ride, Bike& bike, bool is_held) {
    constexpr float SLOWEST = 6;
    constexpr float SHORTEST = 0.15f;  // seconds
    const Body& body = bike.body;
    if (bike.wheelie_timer > 0) {
        bike.wheelie_timer += ride.length.seconds;
        if (bike.wheelie_timer > SHORTEST && !is_held) {
            bike.wheelie_timer = 0;
        }
    } else if (is_held && body.speed > SLOWEST && bike.state == BikeState::RIDING) {
        bike.wheelie_timer = ride.length.seconds;
        ride.send({.kind = RideEventKind::WHEELIE, .rider = bike.racer, .place = body.pos, .velocity = body.vel});
        bike.wheel[WheelPlace::FRONT].new_state = WheelState::AIR;
        bike.new_state = BikeState::WHEELIE;
    }
    if ((bike.state != BikeState::RIDING && bike.state != BikeState::WHEELIE) || body.speed < SLOWEST) {
        bike.wheelie_timer = 0;
    }
}

}  // namespace

RideControls RR_racerPlayerControls(Rider& rider, const RiderInput& input) {
    constexpr float ONE_OVER_FULL = 0.02f;
    constexpr float MOST_AIR_ANGLE = 0.6632251f;  // 38 degrees
    constexpr float FULL_THROTTLE = 255;
    Bike& bike = rider.machine;
    RideControls controls;
    controls.held = input.buttons;
    controls.changed = input.buttons ^ rider.buttons_before;
    rider.buttons_before = input.buttons;
    if (bike.tumbling) {
        return controls;
    }
    const float x = stickBeyondDead(input.steer);
    const float y = stickBeyondDead(input.pitch);
    bike.stick_pitch = (y + STICK_FULL) * 0.01f;
    controls.throttle = bike.params.max_rpm * (static_cast<float>(input.throttle) / FULL_THROTTLE);
    if (x == 0) {
        controls.steer.x = bike.safe_center * 0.15f;
    } else if (bike.state != BikeState::RIDING) {
        controls.steer.x = bike.safe_center + x * ONE_OVER_FULL * 0.45f * bike.safe_angle;
    } else {
        controls.steer.x = bike.safe_center + x * ONE_OVER_FULL * bike.safe_angle;
    }
    controls.turn = x * ONE_OVER_FULL * bike.max_turn_angle;
    controls.steer.y = y * ONE_OVER_FULL * MOST_AIR_ANGLE;
    controls.steer.z = -x * ONE_OVER_FULL * MOST_AIR_ANGLE;
    return controls;
}

void applyControls(Ride& ride, Rider& rider, RideControls controls) {
    filterControls(ride, rider, controls);
    if (rider.body.daze_timer != 0) {
        RR_racerControlsRelease(rider, controls);
    }
    RR_bikeApplyControls(ride, rider, controls);
}

void filterControls(const Ride& ride, Rider& rider, RideControls& controls) {
    switch (rider.controls_filter) {
        case ControlsFilter::NONE: break;
        case ControlsFilter::NO_CONTROLS: RR_racerNoControls(controls); break;
        case ControlsFilter::AT_START:
            if (rider.control == RiderControl::COMPUTER) {
                RR_cpuWaitControls(ride.world, rider, controls);
            } else {
                RR_racerControlsAtStart(controls);
            }
            break;
        case ControlsFilter::ROLL_OUT: RR_racerControlsRollOut(controls); break;
        case ControlsFilter::WAIT_FOR_LEADER: {
            const std::vector<TrackPos>& order = ride.world.race.order;
            // Whom a mod has wait there or ride on patrol is nobody to set off after, and who waits by its word stays.
            const auto first = std::ranges::find_if(order, [&](const TrackPos& place) {
                const Rider* const other = ride.world.riders.find(place.rider);
                return other == nullptr || other->police.duty == PoliceDuty::NONE;
            });
            const bool has_passed = rider.police.duty == PoliceDuty::NONE && first != order.end() && first->dist > order[static_cast<std::size_t>(rider.order)].dist;
            RR_racerControlsWaitForLeader(rider, controls, has_passed);
            break;
        }
    }
}

void RR_racerNoControls(RideControls& controls) {
    controls = {};
    controls.held = {RideButton::BRAKE};
}

void RR_racerControlsRelease(Rider& rider, RideControls& controls) {
    stopAttack(rider.body.attack, true);
    controls.held = {};
    controls.changed = {};
    controls.turn = 0;
    controls.steer = {};
}

void RR_racerControlsAtStart(RideControls& controls) {
    controls.changed = controls.changed & WEAPON_BUTTONS;
    controls.held = controls.held & WEAPON_BUTTONS;
    controls.held.set(RideButton::BRAKE, true);
    controls.turn = 0;
    controls.steer = {};
}

void RR_racerControlsRollOut(RideControls& controls) {
    constexpr float MOST_LEAN = 0.08726646f;  // 5 degrees
    controls.changed = controls.changed & WEAPON_AND_TAUNT;
    controls.held = controls.held & WEAPON_AND_TAUNT;
    controls.held.set(RideButton::BRAKE, true);
    controls.throttle = IDLE_RPM;
    controls.turn = 0;
    controls.steer = {RR_clampF(controls.steer.x, -MOST_LEAN, MOST_LEAN), 0, 0};
}

void RR_racerControlsWaitForLeader(Rider& rider, RideControls& controls, bool has_leader_passed) {
    if (has_leader_passed) {
        rider.controls_filter = ControlsFilter::NONE;
        rider.machine.engine_off = false;
    }
    RR_racerControlsAtStart(controls);
}

// Up when the engine would pull as hard in the next gear, by the two straight lines of RR_bikeEngineTorque, or when it
// can't turn faster. Down when it wouldn't get past peak_rpm there.
void RR_bikeAutoShift(Bike& bike) {
    constexpr float RPM_KICK = 1000;  // so that it can be heard
    const BikeParams& params = bike.params;
    if (bike.state == BikeState::AIRBORNE || bike.wheel[WheelPlace::REAR].state == WheelState::SLIDING) {
        return;
    }
    const bool is_riding = bike.state != BikeState::STOPPED;
    if (is_riding && bike.gear < params.max_gear) {
        const float rising_slope = (params.max_torque - params.idle_torque) / (params.peak_rpm - IDLE_RPM);
        const float falling_slope = (params.redline_torque - params.max_torque) / (params.max_rpm - params.peak_rpm);
        const float rpm = rpmInGear(bike, bike.gear + 1);
        const float equal_torque_rpm =
            (params.max_torque - params.idle_torque - falling_slope * params.peak_rpm + rising_slope * IDLE_RPM + falling_slope * bike.rpm) / rising_slope;
        if (equal_torque_rpm <= rpm || params.max_rpm <= bike.rpm) {
            bike.rpm = rpm;
            bike.gear++;
            bike.avg_rpm += RPM_KICK;
        }
    }
    if (params.min_gear < bike.gear) {
        const float rpm = rpmInGear(bike, bike.gear - 1);
        if (rpm <= params.peak_rpm) {
            if (is_riding) {
                bike.avg_rpm += RPM_KICK;
            }
            bike.rpm = rpm;
            bike.gear--;
        }
    }
}

void RR_bikeApplyControls(Ride& ride, Rider& rider, const RideControls& controls) {
    constexpr float OVER_REV = 1.25f;
    Bike& bike = rider.machine;
    const float max_rpm = bike.params.max_rpm;
    bike.desired_rpm = bike.desired_rpm * (1 - ride.handling.throttle) + controls.throttle * ride.handling.throttle;
    if (max_rpm < bike.desired_rpm) {
        bike.desired_rpm = max_rpm;
    }
    if (bike.auto_shift) {
        RR_bikeAutoShift(bike);
    }
    if (max_rpm * OVER_REV < bike.rpm) {
        bike.rpm = max_rpm * OVER_REV;
    }
    if (controls.held.has(RideButton::BRAKE)) {
        bike.brake_timer += ride.length.seconds;
    } else {
        bike.brake_timer = 0;
    }
    bike.extend_crash = controls.held.has(RideButton::TAUNT);
    bike.turn_angle += (controls.turn - bike.turn_angle) * ride.handling.steer;
    bike.desired_roll = controls.steer.x;
    updateWheelie(ride, bike, controls.held.has(RideButton::WHEELIE));
    if (bike.tumbling) {
        if (controls.held.has(RideButton::NEXT_WEAPON) && controls.changed.has(RideButton::NEXT_WEAPON)) {
            selectNextWeapon(ride, rider);
        }
        return;
    }
    if (bike.state == BikeState::AIRBORNE) {
        turnInAir(bike, controls.steer);
    }
    lean(ride, rider);
    RR_riderAttackControls(ride, rider, controls.held, controls.changed, controls.steer.x);
}
