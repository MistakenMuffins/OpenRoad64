#include "rider_sight.hpp"

#include <algorithm>
#include <utility>

#include "game/things/seats.hpp"

namespace {

constexpr float GROUND_TO_METRES = 0.25f;
constexpr float SKID_SPEED = 10;  // below it, wheels leave no marks

WheelTrack wheelTrackOf(const World& world, const Rider& rider, WheelPlace place, BikePoint point) {
    const Bike& bike = rider.machine;
    const BikeWheel& wheel = bike.wheel[place];
    const bool is_on_top = bike.on_top[point] || world.vehicles.find(bike.vehicle_under[point]) != nullptr;
    const bool is_down = bike.hop_step == 0 && !(bike.airborne_timer > 0) &&
                          bike.obj[point].now.surface != Surface::WATER && !is_on_top;
    const bool skids = wheel.state == WheelState::SLIDING ||
                       (rider.control == RiderControl::PLAYER && wheel.state == WheelState::ROLLING && wheel.sliding_fract > 0);
    return {wheel.pos, wheel.normal_axis, is_down && skids && bike.body.speed >= SKID_SPEED, is_down, bike.obj[point].color};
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

// All that moves evenly from one step to the next.
template <typename Sight>
auto placesOf(Sight& sight) { return std::array{&sight.bike_place, &sight.bike_middle, &sight.rider_place, &sight.body_place, &sight.rear.place}; }
template <typename Sight>
auto rotationsOf(Sight& sight) { return std::array{&sight.bike_rotation, &sight.rider_rotation, &sight.bike_shadow_rotation, &sight.rider_shadow_rotation}; }
template <typename Sight>
auto numbersOf(Sight& sight) {
    return std::array{&sight.bike_ground, &sight.rider_ground, &sight.bike.rear.suspension_travel, &sight.bike.front.suspension_travel};
}

// From the decomp's RR_weaponBodyUpdate.
WeaponSpray sprayOf(const World& world, const RiderBody& rider) {
    const RiderAttack& attack = rider.attack;
    const AttackMoveTuning& move = world.content.ride_tuning.attack_moves[rider.seat][attack.timing];
    WeaponSpray spray;
    if (!attack.attacking || !attack.blow_released || !attack.is_placed || attack.time < move.hit_start || attack.time > move.hit_end ||
        !(isSpray(attack.move) || isZap(attack.move))) {
        return spray;
    }
    spray.part = move.hit_end > move.hit_start ? (attack.time - move.hit_start) / (move.hit_end - move.hit_start) : 1;
    float tip = 0;  // how far beyond the middle of the weapon
    if (isSpray(attack.move)) {
        spray.kind = WeaponSpray::Kind::MACE;
        tip = spray.part * 0.6f + 0.15f;
    } else {
        spray.kind = WeaponSpray::Kind::ZAP;
        tip = attack.move >= AttackMove::TAZER ? spray.part * 0.15f + 0.35f : spray.part * 0.2f + 0.55f;
    }
    spray.direction = attack.direction;
    spray.from_body = RR_vec3Add(RR_vec3Sub(attack.body.pos, rider.body.pos), RR_vec3Scale(attack.direction, tip));
    return spray;
}

// Straight from `before` to `now`.
RiderSight pathBetween(const ShownRider& rider, float part) {
    const RiderSight& before = rider.before;
    const RiderSight& now = rider.now;
    RiderSight state = now;
    const auto places = placesOf(state);
    for (std::size_t i = 0; i < places.size(); i++) {
        *places[i] = RR_vec3Lerp(*placesOf(before)[i], *placesOf(now)[i], part);
    }
    const auto rotations = rotationsOf(state);
    for (std::size_t i = 0; i < rotations.size(); i++) {
        *rotations[i] = RR_quatSlerp(part, *rotationsOf(before)[i], *rotationsOf(now)[i]);
    }
    const auto numbers = numbersOf(state);
    for (std::size_t i = 0; i < numbers.size(); i++) {
        *numbers[i] = numberBetween(*numbersOf(before)[i], *numbersOf(now)[i], part);
    }
    state.bike_color = colorBetween(before.bike_color, now.bike_color, part);
    state.rider_color = colorBetween(before.rider_color, now.rider_color, part);
    for (float RiderLook::* const time : {&RiderLook::brake_time, &RiderLook::wheelie_time, &RiderLook::airborne_time, &RiderLook::slide_time,
                                          &RiderLook::start_time, &RiderLook::dazed_for, &RiderLook::attack_place, &RiderLook::finish_time,
                                          &RiderLook::crash_time, &RiderLook::gesture_time}) {
        state.rider.*time = timeBetween(before.rider.*time, now.rider.*time, part);
    }
    return state;
}

SightGap gapBetween(const RiderSight& from, const RiderSight& to) {
    SightGap gap;
    for (std::size_t i = 0; i < gap.places.size(); i++) {
        gap.places[i] = RR_vec3Sub(*placesOf(to)[i], *placesOf(from)[i]);
    }
    for (std::size_t i = 0; i < gap.rotations.size(); i++) {
        const Quat& start = *rotationsOf(from)[i];
        gap.rotations[i] = RR_quatMul(*rotationsOf(to)[i], {-start.x, -start.y, -start.z, start.w});
    }
    for (std::size_t i = 0; i < gap.numbers.size(); i++) {
        gap.numbers[i] = *numbersOf(to)[i] - *numbersOf(from)[i];
    }
    return gap;
}

void addGap(RiderSight& sight, const SightGap& gap, float part) {
    for (std::size_t i = 0; i < gap.places.size(); i++) {
        *placesOf(sight)[i] = RR_vec3Add(*placesOf(sight)[i], RR_vec3Scale(gap.places[i], part));
    }
    for (std::size_t i = 0; i < gap.rotations.size(); i++) {
        *rotationsOf(sight)[i] = RR_quatMul(RR_quatSlerp(part, Quat{}, gap.rotations[i]), *rotationsOf(sight)[i]);
    }
    for (std::size_t i = 0; i < gap.numbers.size(); i++) {
        *numbersOf(sight)[i] += gap.numbers[i] * part;
    }
}

// The bike's place and motion are those of what they sit in already: see things/seats.cpp.
void sitDown(const World& world, const Rider& rider, RiderSight& state) {
    constexpr float BIKE_REACH = 1, BIKE_HEIGHT = 1.5f;  // metres: what the usual distances are made for
    constexpr float USUAL_DISTANCE = 6.2f;               // DISTANCE_ONE_VIEW
    constexpr float STEEPEST = 0.6f;                     // radians
    constexpr float MOVES = 5;                           // metres a second over the ground, as for a bike
    constexpr float BACKS_UP = 10;                       // the same: a vehicle that goes backwards faster than that is sliding
    const Seat& seat = rider.seat;
    const Body& body = rider.machine.body;
    const Vec3f size = seatSize(world, seat);
    state.is_seated = true;
    state.camera_reach = seat.camera_distance != FITS_SIZE ? seat.camera_distance - USUAL_DISTANCE : std::max(std::max(size.x, size.y) * 0.5f - BIKE_REACH, 0.0f) * 1.3f + std::max(size.z - BIKE_HEIGHT, 0.0f);
    if (seat.camera_height != FITS_SIZE) {
        state.bike_middle.z += seat.camera_height - size.z * 0.5f;
    }
    const float speed = RR_vec2Length(RR_vec3ToVec2(body.vel));
    const bool goes_back = RR_vec3Dot(body.vel, body.axes.x) < 0;
    state.follows_nose = speed <= MOVES || (goes_back && (seat.object || speed < BACKS_UP));
    state.top = size.z * 0.5f;
    state.bike_has_shadow = state.rider_has_shadow = false;
    for (WheelTrack* const wheel : {&state.rear, &state.front}) {
        wheel->leaves_mark = wheel->is_down = false;
    }
    // The camera stays level where a car leans on its springs or rolls over.
    state.bike_euler.x = 0;
    state.terrain_pitch = std::clamp(state.terrain_pitch, -STEEPEST, STEEPEST);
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
    const RiderAttack& attack = body.attack;
    look.is_attacking = attack.time != 0;
    look.attack = attack.move;
    look.attack_side = attack.side;
    look.attack_place = attack.anim_time;
    look.weapon = attack.weapon;
    look.shows_weapon = attack.shows_weapon;
    state.spray = sprayOf(world, body);
    state.is_it = rider.info.is_it;
    if (rider.finish_step != 0) {
        look.finish_time = static_cast<float>(world.step - rider.finish_step + 1) * world.rules.stepSeconds();
        look.finish_pose = rider.finish_pose;
    }
    if (!rider.gesture.kind.empty()) {
        if (const std::optional<std::uint32_t> number = world.content.gestures.kinds.numberOf(rider.gesture.kind)) {
            look.gesture = static_cast<int>(*number);
            look.gesture_time = gestureSeconds(world, rider.gesture);
            look.gesture_end = world.content.gestures.kinds[*number].value.end;
            if (rider.gesture.use == GestureUse::TAUNT) {
                look.gesture_end = GestureEnd::STOPS;
            } else if (rider.gesture.use == GestureUse::FINISH && look.gesture_end == GestureEnd::STOPS) {
                look.gesture_end = GestureEnd::STAYS;
            }
            look.gesture_hides_attack = rider.gesture.use == GestureUse::TAUNT;
        }
    }
    look.is_tumbling = bike.tumbling;
    look.crash_time = bike.crash_timer;
    look.fall_pose = body.fall_pose;

    const GroundPoint& feet = body.obj[BodyEnd::FEET];
    state.bike_color = bike.obj[BikePoint::FRONT_WHEEL].color;
    state.rider_color = bike.rider_on ? state.bike_color : feet.color;

    state.bike_has_shadow = bike.obj[BikePoint::BODY].now.surface != Surface::WATER;
    state.rider_has_shadow = bike.rider_on ? state.bike_has_shadow : body.body.no_rest && !body.body.at_rest && feet.now.surface != Surface::WATER;
    state.bike_ground = bike.rear_ground_z;
    state.rider_ground = body.on_bike ? bike.rear_ground_z : feet.z * GROUND_TO_METRES;
    state.bike_shadow_rotation = RR_eulerToQuat({bike.bank_angle, bike.terrain_pitch, bike.body.euler.z});
    state.rider_shadow_rotation = body.on_bike ? state.bike_shadow_rotation : RR_eulerToQuat({0, 0, body.body.euler.z});

    state.rear = wheelTrackOf(world, rider, WheelPlace::REAR, BikePoint::REAR_WHEEL);
    state.front = wheelTrackOf(world, rider, WheelPlace::FRONT, BikePoint::FRONT_WHEEL);

    state.is_on_bike = body.on_bike;
    state.is_finished = rider.finish_step != 0;
    constexpr float SECONDS_BUSTED = 5;  // from RR_racerCheckRespawn: the time after which others are put back
    state.is_racing = rider.info.racing;
    state.is_out = rider.is_out;
    state.has_left = rider.is_out && (!rider.info.busted || bike.crash_timer > SECONDS_BUSTED);
    state.bike_middle = bike.draw_pos;
    state.bike_euler = bike.body.euler;
    state.velocity = bike.body.vel;
    state.speed = bike.body.speed;
    state.terrain_pitch = bike.terrain_pitch;
    state.body_place = body.body.pos;
    if (isSeated(rider)) {
        sitDown(world, rider, state);
    }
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
        riders.push_back({.id = id, .bike = bike, .figure = figure, .model = {}, .attachments = {}, .now = now, .before = now, .jumped = true, .catch_up = {}, .gap = {}});
        return;
    }
    found->bike = bike;
    found->figure = figure;
    found->before = found->now;
    found->now = now;
    found->jumped = hasJumped(found->before, now, step_seconds);
    found->catch_up.nextStep();
    if (found->jumped) {
        found->catch_up = {};
    }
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
            ShownRider& shown = *std::ranges::find(riders, id, &ShownRider::id);
            shown.model = rider.model;
            shown.attachments = rider.attachments;
            shown.kind = rider.bike;
            shown.has_lights = rider.has_lights;
            shown.lights = rider.lights;
            shown.hidden_pieces = rider.hidden_pieces;
        }
    }
}

void redoShownRiders(std::vector<ShownRider>& riders, std::span<const ShownRider> riders_before, const World& world, float part,
                     std::span<const RiderCorrection> corrections) {
    const std::vector<ShownRider> replaced = std::exchange(riders, {riders_before.begin(), riders_before.end()});
    updateShownRiders(riders, world, corrections);
    for (ShownRider& rider : riders) {
        const ShownRider* const last = findRider(replaced, rider.id);
        if (last != nullptr && !last->jumped && !rider.jumped) {
            rider.gap = gapBetween(pathBetween(rider, part), sightBetween(*last, part));
            rider.catch_up.begin = part;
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
    RiderSight state = pathBetween(rider, part);
    if (const float left = rider.catch_up.left(part); left > 0) {
        addGap(state, rider.gap, left);
    }
    return state;
}
