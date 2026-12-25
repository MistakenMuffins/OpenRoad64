#include "rider_sight.hpp"

#include <algorithm>

namespace {

constexpr float GROUND_TO_METRES = 0.25f;
constexpr float SKID_SPEED = 10;  // below it, wheels leave no marks

WheelTrack wheelTrackOf(const Rider& rider, WheelPlace place, BikePoint point) {
    const Bike& bike = rider.machine;
    const BikeWheel& wheel = bike.wheel[place];
    // Later, with the traffic: none on a vehicle either.
    const bool can_mark = bike.body.speed >= SKID_SPEED && bike.hop_step == 0 && !(bike.airborne_timer > 0) &&
                          bike.obj[point].now.surface != Surface::WATER && !bike.on_top[point];
    const bool skids = wheel.state == WheelState::SLIDING ||
                       (rider.control == RiderControl::PLAYER && wheel.state == WheelState::ROLLING && wheel.sliding_fract > 0);
    return {wheel.pos, wheel.normal_axis, can_mark && skids, bike.obj[point].color};
}

// Time that goes on is mixed; what has just begun or ended is not.
float timeBetween(float before, float now, float part) { return before > 0 && now > before ? before + (now - before) * part : now; }
float numberBetween(float before, float now, float part) { return before + (now - before) * part; }

std::array<std::uint8_t, 3> colorBetween(const std::array<std::uint8_t, 3>& before, const std::array<std::uint8_t, 3>& now, float part) {
    std::array<std::uint8_t, 3> color{};
    for (std::size_t i = 0; i < color.size(); i++) {
        color[i] = static_cast<std::uint8_t>(numberBetween(before[i], now[i], part) + 0.5f);
    }
    return color;
}

// Nobody rides that fast, and nobody gets up from a fall but by being put back.
bool hasJumped(const RiderSight& before, const RiderSight& now, float step_seconds) {
    return (before.rider.is_tumbling && !now.rider.is_tumbling) || RR_vec3Distance(before.bike_place, now.bike_place) > FASTEST_SHOWN * step_seconds;
}

}  // namespace

RiderSight riderSightOf(const World& world, const Rider& rider) {
    const Bike& bike = rider.machine;
    const RiderBody& body = rider.body;
    RiderSight state;
    state.bike_place = bike.draw_rear_pos;
    state.bike_rotation = bike.body.quat;
    state.rider_place = body.draw_pos;
    state.rider_rotation = body.body.quat;

    state.bike.speed = bike.body.speed;
    state.bike.is_in_air = bike.airborne_timer > 0 || bike.hop_step != 0;
    state.bike.rear = {bike.wheel[WheelPlace::REAR].omega, bike.rear_sus_travel};
    state.bike.front = {bike.wheel[WheelPlace::FRONT].omega, bike.front_sus_travel};

    RiderLook& look = state.rider;
    look.seat = body.seat;
    look.speed = bike.body.speed;
    look.wanted_lean = bike.desired_roll;
    look.stick_pitch = bike.stick_pitch;
    look.brake_time = bike.brake_timer;
    look.wheelie_time = bike.wheelie_timer;
    look.airborne_time = bike.airborne_timer;
    look.slide_time = bike.slide_timer;
    look.slide_kind = bike.slide_anim;
    look.start_time = bike.start_timer;
    look.blind_time = body.blind_time;
    look.stun_time = body.stun_time;
    look.dazed_for = body.daze_timer;
    // The attack and the weapon follow here once the race has them.
    if (rider.finish_step != 0) {
        look.finish_time = static_cast<float>(world.step - rider.finish_step + 1) * world.rules.stepSeconds();
        look.finish_pose = rider.finish_pose;
    }
    look.is_tumbling = bike.tumbling;
    look.crash_time = bike.crash_timer;
    look.fall_pose = body.fall_pose;

    const GroundPoint& feet = body.obj[RiderEnd::FEET];
    state.bike_color = bike.obj[BikePoint::FRONT_WHEEL].color;
    state.rider_color = bike.rider_on ? state.bike_color : feet.color;

    state.bike_has_shadow = bike.obj[BikePoint::BODY].now.surface != Surface::WATER;
    state.rider_has_shadow = bike.rider_on ? state.bike_has_shadow : body.body.no_rest && !body.body.at_rest && feet.now.surface != Surface::WATER;
    state.bike_ground = bike.rear_ground_z;
    state.rider_ground = body.on_bike ? bike.rear_ground_z : feet.z * GROUND_TO_METRES;
    state.bike_shadow_rotation = RR_eulerToQuat({bike.bank_angle, bike.terrain_pitch, bike.body.euler.z});
    state.rider_shadow_rotation = body.on_bike ? state.bike_shadow_rotation : RR_eulerToQuat({0, 0, body.body.euler.z});

    state.rear = wheelTrackOf(rider, WheelPlace::REAR, BikePoint::REAR_WHEEL);
    state.front = wheelTrackOf(rider, WheelPlace::FRONT, BikePoint::FRONT_WHEEL);

    state.is_on_bike = body.on_bike;
    state.is_finished = rider.finish_step != 0;
    state.is_out = rider.is_out;
    state.bike_middle = bike.draw_pos;
    state.bike_euler = bike.body.euler;
    state.velocity = bike.body.vel;
    state.speed = bike.body.speed;
    state.terrain_pitch = bike.terrain_pitch;
    state.body_place = body.body.pos;
    return state;
}

namespace {

void correct(RiderSight& sight, const RiderCorrection& by) {
    for (Vec3f* const place : {&sight.bike_place, &sight.bike_middle, &sight.rear.place, &sight.front.place}) {
        *place = RR_vec3Add(*place, by.bike_place);
    }
    sight.bike_rotation = RR_quatMul(by.bike_turn, sight.bike_rotation);
    for (Vec3f* const place : {&sight.rider_place, &sight.body_place}) {
        *place = RR_vec3Add(*place, by.rider_place);
    }
    sight.rider_rotation = RR_quatMul(by.rider_turn, sight.rider_rotation);
}

}  // namespace

void updateShownRider(std::vector<ShownRider>& riders, RiderId id, const TextId& bike, const RiderFigure& figure, const RiderSight& now, float step_seconds) {
    const auto found = std::ranges::find(riders, id, &ShownRider::id);
    if (found == riders.end()) {
        riders.push_back({id, bike, figure, now, now, true});
        return;
    }
    found->bike = bike;
    found->figure = figure;
    found->before = found->now;
    found->now = now;
    found->jumped = hasJumped(found->before, now, step_seconds);
}

void updateShownRiders(std::vector<ShownRider>& riders, const World& world, std::span<const RiderCorrection> corrections) {
    std::erase_if(riders, [&](const ShownRider& shown) {
        const Rider* const rider = world.riders.find(shown.id);
        return rider == nullptr || !rider->is_active;
    });
    for (auto [id, rider] : world.riders) {
        if (rider.is_active) {
            const BikeKind* const kind = world.content.bikes.find(rider.bike);
            const TextId& bike = kind != nullptr && !kind->looks_like.empty() ? kind->looks_like : rider.bike;
            RiderSight sight = riderSightOf(world, rider);
            if (const auto correction = std::ranges::find(corrections, id, &RiderCorrection::id); correction != corrections.end()) {
                correct(sight, *correction);
            }
            updateShownRider(riders, id, bike, rider.figure, sight, world.rules.stepSeconds());
        }
    }
}

const ShownRider* findRider(std::span<const ShownRider> riders, RiderId id) {
    const auto found = std::ranges::find(riders, id, &ShownRider::id);
    return found == riders.end() ? nullptr : &*found;
}

RiderSight sightBetween(const ShownRider& rider, float part) {
    if (rider.jumped) {
        return rider.now;
    }
    const RiderSight& before = rider.before;
    const RiderSight& now = rider.now;
    RiderSight state = now;
    state.bike_place = RR_vec3Lerp(before.bike_place, now.bike_place, part);
    state.bike_rotation = RR_quatSlerp(part, before.bike_rotation, now.bike_rotation);
    state.rider_place = RR_vec3Lerp(before.rider_place, now.rider_place, part);
    state.rider_rotation = RR_quatSlerp(part, before.rider_rotation, now.rider_rotation);
    state.body_place = RR_vec3Lerp(before.body_place, now.body_place, part);
    state.rear.place = RR_vec3Lerp(before.rear.place, now.rear.place, part);
    state.bike_color = colorBetween(before.bike_color, now.bike_color, part);
    state.rider_color = colorBetween(before.rider_color, now.rider_color, part);
    state.bike_ground = numberBetween(before.bike_ground, now.bike_ground, part);
    state.rider_ground = numberBetween(before.rider_ground, now.rider_ground, part);
    state.bike_shadow_rotation = RR_quatSlerp(part, before.bike_shadow_rotation, now.bike_shadow_rotation);
    state.rider_shadow_rotation = RR_quatSlerp(part, before.rider_shadow_rotation, now.rider_shadow_rotation);

    state.bike.rear.suspension_travel = numberBetween(before.bike.rear.suspension_travel, now.bike.rear.suspension_travel, part);
    state.bike.front.suspension_travel = numberBetween(before.bike.front.suspension_travel, now.bike.front.suspension_travel, part);
    for (float RiderLook::* const time : {&RiderLook::brake_time, &RiderLook::wheelie_time, &RiderLook::airborne_time, &RiderLook::slide_time,
                                          &RiderLook::start_time, &RiderLook::dazed_for, &RiderLook::attack_place, &RiderLook::finish_time,
                                          &RiderLook::crash_time}) {
        state.rider.*time = timeBetween(before.rider.*time, now.rider.*time, part);
    }
    return state;
}
