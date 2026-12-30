#include "game/things/seats.hpp"

#include <algorithm>
#include <cmath>
#include <optional>

#include "game/cars/car_driver.hpp"
#include "game/cars/car_tuning.hpp"
#include "game/cars/free_cars.hpp"
#include "game/core/angles.hpp"
#include "game/core/numbers.hpp"
#include "game/core/quat.hpp"
#include "game/physics/attack.hpp"
#include "game/physics/bike_controls.hpp"
#include "game/physics/rider_step.hpp"
#include "game/race/racer_info.hpp"
#include "game/riders/cpu_rider.hpp"
#include "game/things/motion.hpp"

namespace {

// --- The controls ---

// As the original reads the stick for a bike: see bike_controls.cpp.
constexpr float STICK_DEAD = 5, STICK_WAY = 50;
constexpr float FULL_THROTTLE = 255;

CarControls controlsFor(const Rider& rider, const Vehicle& car, const RiderInput& input) {
    constexpr float NEARLY_STANDS = 0.5f;  // metres a second
    if (rider.controls_filter != ControlsFilter::NONE) {
        return {.brake = 1};  // before the start and after the finish
    }
    const auto stick = static_cast<float>(input.steer);
    CarControls controls;
    controls.steer = std::copysign(RR_clampF((std::fabs(stick) - STICK_DEAD) / STICK_WAY, 0, 1), stick);
    controls.throttle = static_cast<float>(input.throttle) / FULL_THROTTLE;
    controls.has_handbrake = input.buttons.has(RideButton::WHEELIE);
    const bool brakes = input.buttons.has(RideButton::BRAKE);
    const bool is_ahead = RR_vec3Dot(car.body.vel, car.body.axes_next.x) > NEARLY_STANDS;
    controls.reverses = brakes && !is_ahead && controls.throttle == 0;
    if (controls.reverses) {
        controls.throttle = 1;
    }
    controls.brake = brakes && !controls.reverses ? 1.0f : 0.0f;
    return controls;
}

RiderInput inputOf(const RiderOrders& orders) { return {.steer = orders.steer, .pitch = orders.pitch, .throttle = orders.throttle, .buttons = orders.buttons}; }

// --- Being there ---

// What carries them: where it is now and where it will be after the next step.
struct Carrier {
    Vec3f foot, foot_next;
    Quat turn, turn_next;
    Vec3f vel, spin;
};

std::optional<Carrier> carrierOf(const World& world, const Seat& seat) {
    if (const Vehicle* const car = world.vehicles.find(seat.vehicle)) {
        const Body& body = car->body;
        return Carrier{body.pos, body.pos_next, body.quat, body.quat_next, body.vel, body.ang_vel};
    }
    if (const MovingObject* const object = world.objects.find(seat.object)) {
        const auto kind = static_cast<std::size_t>(object->kind);
        const bool is_known = world.content.things && kind < world.content.things->placed_floors.size();
        const Vec3f floor = {0, 0, is_known ? world.content.things->placed_floors[kind] * object->scale : 0};
        return Carrier{RR_vec3Add(object->pos, RR_quatRotate(object->turn, floor)), RR_vec3Add(object->pos_next, RR_quatRotate(object->turn_next, floor)), object->turn, object->turn_next, object->vel, object->spin};
    }
    return std::nullopt;
}

void moveWith(const Carrier& carrier, float height, Body& body) {
    body.quat = carrier.turn;
    body.quat_next = carrier.turn_next;
    body.axes = RR_quatToAxes(body.quat);
    body.axes_next = RR_quatToAxes(body.quat_next);
    body.euler = RR_axesToEuler(body.axes);
    body.euler_next = RR_axesToEuler(body.axes_next);
    body.pos = RR_vec3Add(carrier.foot, RR_vec3Scale(body.axes.z, height));
    body.pos_next = RR_vec3Add(carrier.foot_next, RR_vec3Scale(body.axes_next.z, height));
    body.vel = body.vel_next = carrier.vel;
    body.speed = body.speed_next = RR_vec3Length(carrier.vel);
    body.ang_vel = body.ang_vel_next = carrier.spin;
    body.ang_mom = {};
    body.at_rest = false;
    body.spheres_ready = false;
    RR_bodyClearForces(body);
    RR_bodyClearImpulses(body);
    RR_bodyStepDelta(body);
}

// The bike has no motion of its own in there: what is told and shown of it is the thing's.
void moveWith(const World& world, const Carrier& carrier, Rider& rider) {
    Bike& bike = rider.machine;
    const Vec3f size = seatSize(world, rider.seat);
    moveWith(carrier, size.z * 0.5f, bike.body);
    moveWith(carrier, size.z * 0.5f, rider.body.body);
    const Axes& axes = bike.body.axes;
    rider.body.on_bike = true;
    rider.body.off_world = bike.off_world = false;
    rider.body.draw_pos = rider.body.body.pos;
    bike.draw_pos = bike.body.pos;
    bike.draw_rear_pos = RR_vec3Sub(carrier.foot, RR_vec3Scale(axes.x, size.x * 0.5f));
    bike.rear_ground_z = carrier.foot.z;
    bike.forward_axis = axes.x;
    bike.side_axis = axes.y;
    bike.normal_axis = axes.z;
    if (Vec3f side = {-axes.x.y, axes.x.x, 0}; RR_vec3Normalize(side) > 0) {
        bike.level_side = side;  // the search for the path goes along it
    }
    bike.terrain_pitch = bike.body.euler.y;
    for (const WheelPlace place : {WheelPlace::FRONT, WheelPlace::REAR}) {
        BikeWheel& wheel = bike.wheel[place];
        wheel.state = wheel.new_state = WheelState::ROLLING;
        wheel.pos = RR_vec3Add(carrier.foot, RR_vec3Scale(axes.x, size.x * (place == WheelPlace::FRONT ? 0.5f : -0.5f)));
    }

    // The needle goes round once from standing to as fast as a vehicle can. Nobody knows that of an object.
    const Vehicle* const car = world.vehicles.find(rider.seat.vehicle);
    bike.speedometer = car != nullptr ? std::fabs(RR_vec3Dot(carrier.vel, axes.x)) : bike.body.speed;
    bike.avg_rpm = car != nullptr ? bike.params.max_rpm * RR_clampF(bike.speedometer / tuningOf(*car).fastest, 0, 1) : 0;
}

// Nothing goes on that they or the bike did, not even a fall.
void sitDown(Rider& rider) {
    Bike& bike = rider.machine;
    bike.tumbling = bike.extend_crash = bike.on_side = bike.hit_hard = false;
    bike.rider_on = true;
    bike.state = bike.new_state = BikeState::RIDING;
    bike.hop_step = 0;
    for (float Bike::* const value : {&Bike::crash_timer, &Bike::crash_anim_timer, &Bike::wheelie_timer, &Bike::slide_timer, &Bike::brake_timer, &Bike::airborne_timer, &Bike::water_depth,
                                      &Bike::desired_roll, &Bike::turn_angle, &Bike::rpm, &Bike::desired_rpm}) {
        bike.*value = 0;
    }
    RR_riderReset(rider.body);
    rider.body.on_bike = true;
    rider.cpu.wants.is_known = false;
}

// --- Getting out ---

void leaveSeat(Ride& ride, Rider& rider) {
    constexpr float FALLS_FROM = 2;    // metres over the ground: from less they only step down
    constexpr float SEARCH_ABOVE = 2;  // metres over the place, from where the ground is looked for
    const BikeKind* const kind = ride.world.content.bikes.find(rider.bike);
    const JoinPlace place = rider.seat.way_out.is_set ? rider.seat.way_out : usualWayOut(ride.world, rider);
    rider.seat = {};
    if (kind == nullptr) {
        return;  // addRider doesn't let that happen
    }
    Bike& bike = rider.machine;
    const bool falls = rider.body.launch_me;
    const float body_health = rider.body.health;
    const float health = bike.health;
    RR_riderReset(rider.body);
    RR_bikeReset(ride, bike, *kind);
    bike.health = health;
    RR_bikePlace(ride, bike, RR_vec3ToVec2(place.pos), place.heading, place.speed, place.pos.z + SEARCH_ABOVE);
    RR_bikeRiderGetOn(ride, rider);
    if (const float above = place.pos.z - bike.rear_ground_z; above > FALLS_FROM) {
        const Vec3f& body = rider.body.body.pos;
        setPosition(ride.world, rider, {body.x, body.y, body.z + above});  // out of something that flies
    }
    bike.engine_off = rider.controls_filter != ControlsFilter::NONE;
    rider.body.launch_me = falls;
    rider.body.health = body_health;
    if (rider.control == RiderControl::COMPUTER) {
        CpuRider self(ride, rider);
        RR_cpuReset(self);
    }
    // In there nobody was put back, however long they were away from the path. That begins now.
    if (rider.path.off_since >= 0) {
        findPathAgain(ride, rider);
        rider.path.off_since = rider.path.off_since >= 0 ? ride.world.race.time : rider.path.off_since;
    }
}

}  // namespace

JoinPlace usualWayOut(const World& world, const Rider& rider) {
    constexpr float BESIDE = 1.2f;  // metres
    const std::optional<Carrier> carrier = carrierOf(world, rider.seat);  // it may be gone
    const Body& body = rider.machine.body;
    const float heading = consoleAtan2(body.axes.x.y, body.axes.x.x);
    const Vec2f ahead = {consoleCos(heading), consoleSin(heading)};
    const float to_left = rider.path.road_offset < 0 ? -1.0f : 1.0f;
    const float away = carrier ? (seatSize(world, rider.seat).y * 0.5f + BESIDE) * to_left : 0;
    const Vec3f foot = carrier ? carrier->foot : body.pos;
    return {true, {foot.x - ahead.y * away, foot.y + ahead.x * away, foot.z}, heading, RR_clampF(body.vel.x * ahead.x + body.vel.y * ahead.y, 0, FASTEST_JOIN)};
}

Vec3f seatSize(const World& world, const Seat& seat) {
    if (const Vehicle* const car = world.vehicles.find(seat.vehicle)) {
        return {car->length, car->width, car->height};
    }
    const MovingObject* const object = world.objects.find(seat.object);
    const auto kind = object != nullptr ? static_cast<std::size_t>(object->kind) : 0;
    const bool is_known = object != nullptr && world.content.things && kind < world.content.things->placed_sizes.size();
    return is_known ? RR_vec3Scale(world.content.things->placed_sizes[kind], object->scale) : Vec3f();
}

RiderId driverOf(const World& world, VehicleId id) {
    for (const auto [rider_id, rider] : world.riders) {
        if (rider.seat.drives && !rider.seat.leaves && rider.seat.vehicle == id) {
            return rider_id;
        }
    }
    return {};
}

bool sitIn(World& world, Rider& rider, const Seat& seat) {
    const std::optional<Carrier> carrier = carrierOf(world, seat);
    if (!carrier || !rider.is_active || rider.is_out || rider.info.busted || rider.machine.health < 0) {
        return false;
    }
    if (!isSeated(rider)) {
        sitDown(rider);
    }
    Vehicle* const car = world.vehicles.find(seat.vehicle);
    const RiderId driver = driverOf(world, seat.vehicle);
    const bool was_driver = driver == rider.machine.racer;
    rider.seat = seat;
    rider.seat.is_players = rider.control == RiderControl::PLAYER;
    rider.seat.drives = car != nullptr && (was_driver || !driver);
    if (rider.seat.drives && !was_driver) {
        takeOver(world, *car);
        car->orders.has_controls = false;
        car->orders.controls = {};
        giveTask(world, *car, CarTask::NONE);
    }
    moveWith(world, *carrier, rider);
    return true;
}

std::optional<OffBike> leaveBike(World& world, Rider& rider, int body_kind, int bike_kind) {
    if (isSeated(rider)) {
        return std::nullopt;
    }
    const RiderBody& body = rider.body;
    const Bike& bike = rider.machine;
    const bool was_on = body.on_bike;
    const auto add = [&](int kind, const Vec3f& place, const Quat& turn, const Vec3f& vel, const Vec3f& spin) {
        const ObjectId id = addObject(world, kind, place, 0);
        MovingObject& object = *world.objects.find(id);
        object.turn = object.turn_next = turn;
        object.vel = vel;
        object.spin = spin;
        object.rider = bike.racer;
        return id;
    };
    const OffBike off = {add(body_kind, body.draw_pos, body.body.quat, was_on ? bike.body.vel : body.body.vel, {}),
                         add(bike_kind, bike.draw_rear_pos, bike.body.quat, bike.body.vel, bike.body.ang_vel)};
    world.objects.find(off.body)->skin = rider.figure.skin;
    world.objects.find(off.bike)->is_loose = true;
    world.objects.find(off.bike)->hidden_pieces = rider.hidden_pieces;
    Seat seat;
    seat.object = off.body;
    if (!sitIn(world, rider, seat)) {
        removeObject(world, off.body);
        removeObject(world, off.bike);
        return std::nullopt;
    }
    return off;
}

std::optional<TextId> modelOfBike(const TextId& bike) { return TextId::parse(std::string(bike.mod()) + ":model_" + bike.text().substr(bike.mod().size() + 1)); }

bool isOffBike(const World& world, RiderId id) {
    const Rider* const rider = world.riders.find(id);
    const MovingObject* const body = rider != nullptr && rider->is_active ? world.objects.find(rider->seat.object) : nullptr;
    return body != nullptr && body->rider == id;
}

void keepSeat(const World& world, Rider& rider, const Seat& seat) {
    sitDown(rider);
    rider.seat = seat;
    goAlong(world, rider);
}

void getOut(Rider& rider, const JoinPlace& way_out) {
    rider.seat.leaves = true;
    rider.seat.way_out = way_out;
}

void goAlong(const World& world, Rider& rider) {
    if (const std::optional<Carrier> carrier = carrierOf(world, rider.seat)) {
        moveWith(world, *carrier, rider);
    }
}

void leaveSeats(Ride& ride) {
    for (auto [id, rider] : ride.world.riders) {
        if (!isSeated(rider)) {
            continue;
        }
        if (!rider.is_active) {
            rider.seat = {};
            continue;
        }
        const bool is_gone = !carrierOf(ride.world, rider.seat);
        const bool falls = rider.body.launch_me || rider.body.health <= 0 || rider.is_out || rider.info.busted;
        // The computer rides on for a player who has left. It rides the race on a bike.
        const bool has_changed = rider.seat.is_players && rider.control == RiderControl::COMPUTER;
        if (is_gone || falls || has_changed || rider.seat.leaves || rider.wish == StateOrder::PUT_BACK) {
            leaveSeat(ride, rider);
        }
    }
}

void driveFromSeat(Ride& ride, Rider& rider, const RiderInput& input) {
    if (!rider.info.finished && !rider.info.cop_finished) {
        RR_racerFollowPath(ride, rider);
    }
    if (rider.controls_filter == ControlsFilter::WAIT_FOR_LEADER) {
        RideControls none;
        RR_racerControlsWaitForLeader(rider, none, hasLeaderPassed(ride.world, rider));
    }
    const bool is_computer = rider.control == RiderControl::COMPUTER;
    const RiderInput given = is_computer ? inputOf(rider.orders) : input;
    rider.buttons_before = given.buttons;
    Vehicle* const car = ride.world.vehicles.find(rider.seat.vehicle);
    const bool has_controls = !is_computer || rider.orders.has_controls;
    if (car == nullptr || !car->is_free || !rider.seat.drives || !has_controls || car->orders.has_controls) {
        return;  // somebody else's hands are on the wheel, or nobody's
    }
    car->orders.controls = controlsFor(rider, *car, given);
    car->orders.has_driver = true;
}

void goAlongAll(Ride& ride) {
    for (auto [id, rider] : ride.world.riders) {
        if (rider.is_active && isSeated(rider)) {
            goAlong(ride.world, rider);
            rider.machine.odometer += rider.machine.speedometer * ride.length.seconds;
        }
    }
}

bool isWhole(const Seat& seat) {
    const auto is_near = [](float metres) { return metres == FITS_SIZE || (metres >= 0 && metres <= FARTHEST_CAMERA); };  // not for NaN either
    return is_near(seat.camera_distance) && is_near(seat.camera_height);
}
