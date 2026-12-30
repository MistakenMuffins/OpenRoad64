#include "game/things/motion.hpp"

#include <cmath>

#include "game/cars/free_cars.hpp"
#include "game/core/angles.hpp"
#include "game/core/numbers.hpp"
#include "game/physics/ground.hpp"
#include "game/things/seats.hpp"

namespace {

constexpr float FAR = 4;  // metres: whoever is moved further has other ground below them

float headingOf(const Axes& axes) { return consoleAtan2(axes.x.y, axes.x.x); }

// --- A body ---

void shift(Body& body, const Vec3f& way) {
    body.pos = RR_vec3Add(body.pos, way);
    body.pos_next = RR_vec3Add(body.pos_next, way);
    body.at_rest = false;
    body.spheres_ready = false;
}

// Where it will be after the next step has to fit, as collisions go by that way.
void giveVelocity(const World& world, Body& body, const Vec3f& vel) {
    body.vel = vel;
    body.speed = RR_vec3Length(vel);
    body.at_rest = false;
    RR_bodyPredictLinear(body, makeStepLength(world.rules.stepSeconds()));
    RR_bodyStepDelta(body);
}

void giveSpin(const World& world, Body& body, const Vec3f& spin) {
    const Vec3f own = alongAxes(spin, body.axes);
    const Vec3f& inertia = body.params.inertia;
    body.ang_vel = spin;
    body.ang_mom = RR_vec3Transform({own.x * inertia.x, own.y * inertia.y, own.z * inertia.z}, body.axes.x, body.axes.y, body.axes.z);
    body.at_rest = false;
    body.spheres_ready = false;
    RR_bodyPredictAngular(body, makeStepLength(world.rules.stepSeconds()));
}

// About the vertical, by so much. What turns it now turns along.
void turnBody(Body& body, float angle) {
    const Quat turn = RR_eulerToQuat({0, 0, angle});
    body.quat = RR_quatNormalize(RR_quatMul(turn, body.quat));
    body.quat_next = RR_quatNormalize(RR_quatMul(turn, body.quat_next));
    body.axes = RR_quatToAxes(body.quat);
    body.axes_next = RR_quatToAxes(body.quat_next);
    body.euler = RR_axesToEuler(body.axes);
    body.euler_next = RR_axesToEuler(body.axes_next);
    body.ang_mom = RR_vec3RotateZ(body.ang_mom, angle);
    body.ang_vel = RR_vec3RotateZ(body.ang_vel, angle);
    body.ang_vel_next = RR_vec3RotateZ(body.ang_vel_next, angle);
    body.spheres_ready = false;
}

// How deep its points are in the ground, for the forces of the next step. That one looks for new ground itself.
template <typename Points, typename Depths>
void moveOffGround(Points& points, Depths& depths, const Vec3f& way) {
    const bool is_far = RR_vec3Length(way) > FAR;
    for (GroundPoint& point : points) {
        if (is_far) {
            RR_objInit(point);
        }
    }
    for (float& depth : depths) {
        depth = is_far ? GROUND_DEPTH_NONE : RR_clampF(depth - way.z, GROUND_DEPTH_NONE, GROUND_DEPTH_MAX);
    }
}

// --- A bike with its rider ---

// One that stands there holds itself still.
void letRoll(Bike& bike) {
    constexpr float STANDS = 0.1f;  // metres a second
    if (bike.body.speed < STANDS || bike.tumbling) {
        return;
    }
    if (bike.state == BikeState::STOPPED) {
        bike.state = bike.new_state = BikeState::RIDING;
    }
    const float ahead = RR_maxF(RR_vec3Dot(bike.body.vel, bike.body.axes.x), 0);
    for (BikeWheel& wheel : bike.wheel) {
        if (wheel.state == WheelState::STOPPED) {
            wheel.state = wheel.new_state = WheelState::ROLLING;
        }
        wheel.omega = ahead / wheel.radius;
    }
}

void throwOffFeet(Person& person) {
    if (person.isUpright()) {
        person.state = person.new_state = PersonState::DOWN;
        person.health = 0;
    }
    person.body.no_rest = true;
}

void turnObject(MovingObject& object, float angle) {
    const Quat turn = RR_eulerToQuat({0, 0, angle});
    object.turn = RR_quatNormalize(RR_quatMul(turn, object.turn));
    object.turn_next = RR_quatNormalize(RR_quatMul(turn, object.turn_next));
}

// A free car's state is where it is at the end of the last step, not a guess about the next one. Resting it wouldn't move.
Body& carToMove(const World& world, Vehicle& car) {
    takeOver(world, car);
    CarMotion& motion = car.state.motion;
    motion.still_seconds = motion.helpless_seconds = motion.righting = 0;
    return car.body;
}

// Whoever sits in something is moved with it. False if they don't.
template <typename Move>
bool withSeat(World& world, Rider& rider, const Move& move) {
    Vehicle* const car = world.vehicles.find(rider.seat.vehicle);
    MovingObject* const object = world.objects.find(rider.seat.object);
    if (car != nullptr) {
        move(*car);
    } else if (object != nullptr) {
        move(*object);
    } else {
        return false;
    }
    goAlong(world, rider);
    return true;
}

Quat quatOf(const Rotation& rotation) { return RR_eulerToQuat({rotation.roll, -rotation.pitch, rotation.heading}); }
Rotation rotationOf(const Axes& axes) { return {headingOf(axes), std::asin(RR_clampF(axes.x.z, -1, 1)), std::atan2(axes.y.z, axes.z.z)}; }

}  // namespace

const Vec3f& positionOf(const Rider& rider) { return rider.body.body.pos; }
const Vec3f& positionOf(const Vehicle& vehicle) { return vehicle.body.pos; }
const Vec3f& positionOf(const Person& person) { return person.body.pos; }
const Vec3f& positionOf(const MovingObject& object) { return object.pos; }

const Vec3f& velocityOf(const Rider& rider) { return rider.body.on_bike ? rider.machine.body.vel : rider.body.body.vel; }
const Vec3f& velocityOf(const Vehicle& vehicle) { return vehicle.body.vel; }
const Vec3f& velocityOf(const Person& person) { return person.body.vel; }
const Vec3f& velocityOf(const MovingObject& object) { return object.vel; }

const Vec3f& spinOf(const Rider& rider) { return rider.body.on_bike ? rider.machine.body.ang_vel : rider.body.body.ang_vel; }
const Vec3f& spinOf(const Vehicle& vehicle) { return vehicle.body.ang_vel; }
const Vec3f& spinOf(const Person& person) { return person.body.ang_vel; }
const Vec3f& spinOf(const MovingObject& object) { return object.spin; }

float headingOf(const Rider& rider) { return headingOf(rider.body.on_bike ? rider.machine.body.axes : rider.body.body.axes); }
float headingOf(const Vehicle& vehicle) { return headingOf(vehicle.body.axes); }
float headingOf(const Person& person) { return headingOf(person.body.axes); }
float headingOf(const MovingObject& object) { return headingOf(RR_quatToAxes(object.turn)); }

Rotation rotationOf(const Quat& turn) { return rotationOf(RR_quatToAxes(turn)); }
Rotation rotationOf(const Vehicle& vehicle) { return rotationOf(vehicle.body.axes); }
Rotation rotationOf(const MovingObject& object) { return rotationOf(object.turn); }

// --- Riders ---

void setPosition(World& world, Rider& rider, const Vec3f& pos) {
    RiderBody& self = rider.body;
    const Vec3f way = RR_vec3Sub(pos, self.body.pos);
    if (withSeat(world, rider, [&](auto& thing) { setPosition(world, thing, RR_vec3Add(positionOf(thing), way)); })) {
        return;
    }
    shift(self.body, way);
    moveOffGround(self.obj, self.depth, way);
    self.off_world = false;
    if (!self.on_bike) {
        return;
    }
    Bike& bike = rider.machine;
    shift(bike.body, way);
    moveOffGround(bike.obj, bike.depth, way);
    bike.off_world = false;
    for (BikeWheel& wheel : bike.wheel) {
        wheel.prev_pos = RR_vec3Add(wheel.prev_pos, way);
    }
    bike.draw_pos = bike.body.pos;
    self.draw_pos = self.body.pos;
    RR_bikeUpdateAxes(bike);
}

void setVelocity(World& world, Rider& rider, const Vec3f& vel) {
    if (withSeat(world, rider, [&](auto& thing) { setVelocity(world, thing, vel); })) {
        return;
    }
    Body& body = rider.body.body;
    if (!rider.body.on_bike) {
        giveVelocity(world, body, vel);
        return;
    }
    Bike& bike = rider.machine;
    const Vec3f before = bike.body.pos_next;
    giveVelocity(world, bike.body, vel);
    letRoll(bike);
    RR_bikeUpdateAxes(bike);
    moveOffGround(bike.obj, bike.depth, RR_vec3Sub(bike.body.pos_next, before));
    // Both at once: a bike that is suddenly faster than its rider throws them off.
    body.vel = bike.body.vel;
    body.vel_next = bike.body.vel_next;
    body.pos_next = RR_vec3Add(body.pos_next, RR_vec3Sub(bike.body.pos_next, before));
    RR_bodyStepDelta(body);
}

void setHeading(World& world, Rider& rider, float heading) {
    if (withSeat(world, rider, [&](auto& thing) { setHeading(world, thing, heading); })) {
        return;
    }
    const float angle = RR_angleDiff(heading, headingOf(rider));
    Body& body = rider.body.body;
    turnBody(body, angle);
    if (rider.body.on_bike) {
        Bike& bike = rider.machine;
        turnBody(bike.body, angle);
        body.pos = RR_vec3Add(bike.body.pos, RR_vec3RotateZ(RR_vec3Sub(body.pos, bike.body.pos), angle));
        body.pos_next = RR_vec3Add(bike.body.pos_next, RR_vec3RotateZ(RR_vec3Sub(body.pos_next, bike.body.pos_next), angle));
        RR_bikeUpdateAxes(bike);
    }
    RR_bodyStepDelta(body);
}

void setSpin(World& world, Rider& rider, const Vec3f& spin) {
    if (withSeat(world, rider, [&](auto& thing) { setSpin(world, thing, spin); })) {
        return;
    }
    if (rider.body.on_bike) {
        giveSpin(world, rider.machine.body, spin);
        RR_bikeUpdateAxes(rider.machine);
    } else {
        giveSpin(world, rider.body.body, spin);
    }
}

void fallOff(Rider& rider) { rider.body.launch_me = rider.body.launch_me || rider.body.on_bike; }

// --- Vehicles ---

void setPosition(World& world, Vehicle& car, const Vec3f& pos) {
    Body& body = carToMove(world, car);
    const Vec3f way = RR_vec3Sub(pos, body.pos);
    shift(body, way);
    car.state.motion.needs_ground = false;
    car.off_world = false;
    if (RR_vec3Length(way) > FAR) {
        RR_objInit(car.obj[0]);
        RR_objInit(car.obj[1]);
        car.state.way = {};
        findPlaceOnPath(world, car);
    }
}

void setVelocity(World& world, Vehicle& car, const Vec3f& vel) {
    Body& body = carToMove(world, car);
    body.vel = body.vel_next = vel;
    body.speed = body.speed_next = RR_vec3Length(vel);
}

void setHeading(World& world, Vehicle& car, float heading) {
    Body& body = carToMove(world, car);
    turnBody(body, RR_angleDiff(heading, headingOf(car)));
}

void setSpin(World& world, Vehicle& car, const Vec3f& spin) {
    Body& body = carToMove(world, car);
    body.ang_vel = body.ang_vel_next = spin;
}

void setRotation(World& world, Vehicle& car, const Rotation& rotation) {
    Body& body = carToMove(world, car);
    body.quat = body.quat_next = quatOf(rotation);
    body.axes = body.axes_next = RR_quatToAxes(body.quat);
    body.euler = body.euler_next = RR_axesToEuler(body.axes);
    body.spheres_ready = false;
}

// --- People ---

void setPosition(World&, Person& person, const Vec3f& pos) {
    const Vec3f way = RR_vec3Sub(pos, person.body.pos);
    shift(person.body, way);
    moveOffGround(person.obj, person.depth, way);
    person.off_world = false;
    person.body.no_rest = true;
}

void setVelocity(World& world, Person& person, const Vec3f& vel) {
    throwOffFeet(person);
    giveVelocity(world, person.body, vel);
}

void setHeading(World&, Person& person, float heading) { turnBody(person.body, RR_angleDiff(heading, headingOf(person))); }

void setSpin(World& world, Person& person, const Vec3f& spin) {
    throwOffFeet(person);
    giveSpin(world, person.body, spin);
}

// --- Objects ---

void setPosition(World&, MovingObject& object, const Vec3f& pos) {
    object.pos_next = RR_vec3Add(object.pos_next, RR_vec3Sub(pos, object.pos));
    object.pos = pos;
    object.needs_ground = false;
    object.still_seconds = 0;
}

void setVelocity(World&, MovingObject& object, const Vec3f& vel) {
    object.vel = vel;
    object.still_seconds = 0;
}

void setHeading(World&, MovingObject& object, float heading) {
    turnObject(object, RR_angleDiff(heading, headingOf(object)));
    object.still_seconds = 0;
}

void setSpin(World&, MovingObject& object, const Vec3f& spin) {
    object.spin = spin;
    object.still_seconds = 0;
}

void setRotation(World&, MovingObject& object, const Rotation& rotation) {
    object.turn = object.turn_next = quatOf(rotation);
    object.still_seconds = 0;
}
