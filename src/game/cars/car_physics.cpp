#include "game/cars/car_physics.hpp"

#include <cmath>

#include "game/cars/car_body.hpp"
#include "game/cars/car_solids.hpp"
#include "game/cars/car_tuning.hpp"
#include "game/cars/car_upright.hpp"
#include "game/cars/car_wheels.hpp"
#include "game/core/angles.hpp"
#include "game/core/numbers.hpp"

namespace {

constexpr float PARTS_PER_SECOND = 120;
constexpr float STILL = 0.12f;      // metres and radians a second: slower than that it stands still
constexpr float REST_AFTER = 0.4f;  // seconds that it has stood still

// What is left of it beyond `most`, on either side.
float beyond(float value, float most) { return value > most ? value - most : value < -most ? value + most : 0; }

// Whether both say the same, more or less.
bool isAlong(const Axes& axes, const Quat& quat) {
    constexpr float CLOSE = 0.02f;
    const Axes right = RR_quatToAxes(quat);
    return RR_vec3Distance(axes.x, right.x) < CLOSE && RR_vec3Distance(axes.y, right.y) < CLOSE && RR_vec3Distance(axes.z, right.z) < CLOSE;
}

// Not for NaN either.
bool isWithin(float value, float most) { return std::fabs(value) <= most; }
bool isWithin(const Vec3f& value, float most) { return isWithin(value.x, most) && isWithin(value.y, most) && isWithin(value.z, most); }

class CarStep {
public:
    CarStep(Ride& ride, Vehicle& car, const CarControls& controls)
        : m_ride(ride), m_car(car), m_motion(car.state.motion), m_tuning(tuningOf(car)), m_body(car, m_tuning), m_wheels(ride, m_tuning, controls),
          m_controls(controls), m_gravity(ride.tuning().gravity), m_reach(m_body.shape.half_length + m_body.shape.half_width) {}

    void run() {
        if (m_motion.needs_ground) {
            putOnGround();
        }
        NearCars cars(m_ride, m_car, m_reach);
        const bool was_pushed = takePushes() || isObjectComing(m_ride, m_body.middle, m_reach);
        if (rests(cars, was_pushed)) {
            m_body.vel = {};
            m_body.spin = {};
            finish();
            return;
        }
        const NearSolids solids(m_ride, m_body.middle, m_reach + RR_vec3Length(m_body.vel) * m_ride.length.seconds + 1);
        if (isRighted(m_motion)) {
            const Righting how = rightCar(m_ride, m_car, solids, m_body, m_motion);
            finish();
            m_car.body.vel = {};  // it was moved by hand, so how far it got says nothing about its speed
            m_car.body.speed = 0;
            if (how == Righting::PUT_ELSEWHERE) {
                arriveAtOnce();
            }
            return;
        }
        const int parts = RR_clampI(wholePart(m_ride.length.seconds * PARTS_PER_SECOND + 0.95f), 1, 30);
        const float seconds = m_ride.length.seconds / static_cast<float>(parts);
        float depth = 0;
        for (int i = 1; i <= parts; i++) {
            depth = moveOn(cars, solids, seconds, static_cast<float>(i) * seconds);
        }
        m_motion.wheels_down = m_wheels.report().touching;
        watchHelpless(m_ride, m_motion, m_body, depth);
        noteStill();
        finish();
        sendEvents();
    }

private:
    // What has hit it since its last step.
    bool takePushes() {
        constexpr float WAKES = 0.05f;  // metres a second
        Body& body = m_car.body;
        const Vec3f push = RR_vec3Scale(body.impulse, m_body.inverse_mass);
        m_body.vel = RR_vec3Add(m_body.vel, push);
        m_body.turnPush(body.ang_impulse);
        RR_bodyClearImpulses(body);
        RR_bodyClearForces(body);
        m_body.limitSpeed();
        return RR_vec3Length(push) > WAKES;
    }

    void putOnGround() {
        GroundPoint point;
        point.x = m_body.middle.x * GROUND_UNITS_PER_METRE;
        point.y = m_body.middle.y * GROUND_UNITS_PER_METRE;
        point.z = m_body.middle.z * GROUND_UNITS_PER_METRE;
        if (RR_objUpdateGround(m_ride.ground, point)) {
            const float height = point.z / GROUND_UNITS_PER_METRE + m_body.weight_height;
            // Its last place comes along: it hasn't come from there, so nobody may be hit by that way.
            m_car.body.pos.z += height - m_body.middle.z;
            m_body.middle.z = height;
        }
        m_motion.needs_ground = false;
    }

    bool holdsStill() const { return m_controls.brake > 0 || m_controls.has_handbrake; }

    bool rests(const NearCars& cars, bool was_pushed) {
        const bool is_let_go = !holdsStill() && (m_motion.controls.brake > 0 || m_motion.controls.has_handbrake);
        const bool is_moving = RR_vec3Length(m_body.vel) > STILL;
        if (m_controls.throttle > 0 || is_moving || was_pushed || is_let_go || (m_motion.still_seconds > 0 && cars.isAnyMoving())) {
            m_motion.still_seconds = 0;
        }
        return m_motion.still_seconds >= REST_AFTER;
    }

    void noteStill() {
        const bool is_still = m_controls.throttle == 0 && m_motion.wheels_down >= 3 && RR_vec3Length(m_body.vel) < STILL && RR_vec3Length(m_body.spin) < STILL;
        m_motion.still_seconds = is_still ? m_motion.still_seconds + m_ride.length.seconds : 0;
    }

    // The front wheels turn to where the wheel is, not all at once. If the rear slides away they turn against it by themselves a
    // little, as anybody would.
    void steer(float seconds) {
        constexpr float TURNS = 2.6f;      // radians a second
        constexpr float SLIDES = 0.12f;    // radians
        constexpr float HELP = 0.6f;
        constexpr float FROM_SPEED = 5;
        const float ahead = RR_vec3Dot(m_body.vel, m_body.axes.x);
        const float aside = RR_vec3Dot(m_body.vel, m_body.axes.y);
        const float most = mostSteerAt(m_car, m_tuning, std::fabs(ahead));
        float wanted = -m_controls.steer * most;
        if (ahead > FROM_SPEED && m_motion.wheels_down > 0) {
            const float slip = consoleAtan2(aside, ahead);
            wanted += HELP * beyond(slip, SLIDES);
        }
        wanted = RR_clampF(wanted, -m_tuning.most_steer, m_tuning.most_steer);
        const float turn = TURNS * seconds;
        m_motion.steer_angle += RR_clampF(wanted - m_motion.steer_angle, -turn, turn);
    }

    void pullDown(float seconds) {
        m_body.vel = RR_vec3Scale(m_body.vel, 1 / (1 + airDrag(m_tuning) * RR_vec3Length(m_body.vel) * seconds));
        m_body.vel.z -= m_gravity * seconds;
    }

    // In the air it turns ever less, and a little towards its wheels, so that a jump rather ends on those.
    void calmDown(float seconds) {
        constexpr float AIR_CALM = 1.2f, AIR_LEVEL = 2.0f;  // each second
        constexpr float SPIN_CALM = 3;
        if (m_motion.air_seconds > 0) {
            m_body.spin = RR_vec3Scale(m_body.spin, 1 / (1 + AIR_CALM * seconds));
            if (m_body.axes.z.z > 0) {
                const Vec3f to_level = RR_vec3Cross(m_body.axes.z, {0, 0, 1});
                m_body.spin = RR_vec3Add(m_body.spin, RR_vec3Scale(to_level, AIR_LEVEL * seconds));
            }
            return;
        }
        // On the ground it may turn as fast as its tires can, and with the handbrake faster; what is more than that fades.
        const float speed = RR_vec3Length(m_body.vel);
        const float usual = m_tuning.grip / RR_maxF(speed, 4) * (m_controls.has_handbrake ? 2.5f : 1.4f);
        const float turning = RR_vec3Dot(m_body.spin, m_body.axes.z);
        const float too_much = beyond(turning, usual);
        m_body.spin = RR_vec3Sub(m_body.spin, RR_vec3Scale(m_body.axes.z, too_much * SPIN_CALM * seconds / (1 + SPIN_CALM * seconds)));
    }

    // How deep it is in something at the end.
    float moveOn(NearCars& cars, const NearSolids& solids, float seconds, float now) {
        steer(seconds);
        pullDown(seconds);
        m_wheels.push(m_body, m_motion.steer_angle, m_motion.air_seconds, seconds);
        if (m_wheels.report().is_off_world) {
            // Nothing is there to stand on: it stays where it is.
            m_body.vel = {};
            m_body.spin = {};
            return 0;
        }
        if (m_wheels.report().touching > 0) {
            m_motion.air_seconds = 0;
        } else {
            m_motion.air_seconds += seconds;
        }
        calmDown(seconds);
        m_body.move(seconds);
        cars.collide(m_body, now, m_car_hit);
        // What stands still comes last, so nobody is pushed into a wall.
        float depth = 0;
        for (int round = 0; round < 2; round++) {
            depth = solids.collide(m_body, m_thing_hit);
            if (depth == 0) {
                break;
            }
        }
        return depth;
    }

    void finish() {
        Body& body = m_car.body;
        m_body.leaveIn(body);
        RR_bodyStepDelta(body);
        constexpr float NO_DRIVE = 1000;  // metres a second: a script has put it under the ground, which lifts it out
        if (RR_vec3Length(body.step) * m_ride.length.rate > NO_DRIVE) {
            arriveAtOnce();
        }
        body.vel = RR_vec3Scale(body.step, m_ride.length.rate);
        body.speed = RR_vec3Length(body.vel);
        body.ang_vel = body.ang_vel_next;
        m_motion.controls = m_controls;
        m_motion.slide = m_wheels.report().slide;
        m_car.off_world = m_wheels.report().is_off_world;
        Vec3f normal = m_wheels.report().normal;
        if (RR_vec3Normalize(normal) > 0) {
            m_car.ground_normal = normal;
            m_car.obj = {m_wheels.ground(true), m_wheels.ground(false)};
        }
        const Vec3f& front = body.axes_next.x;
        Vec3f left = {-front.y, front.x, 0};
        if (RR_vec3Normalize(left) > 0) {
            m_car.level_side = left;
        }
    }

    // It is there without a way: nobody in between may be hit by it.
    void arriveAtOnce() {
        Body& body = m_car.body;
        body.pos = body.pos_next;
        body.euler = body.euler_next;
        body.axes = body.axes_next;
        body.quat = body.quat_next;
        RR_bodyStepDelta(body);
    }

    void sendEvents() {
        constexpr float HIT = 0.8f, LANDING = 2.5f;  // metres a second: less is only touching
        const VehicleId own = ownId();
        const auto send = [&](RideEventKind kind, const CarHit& hit) {
            m_ride.send({.kind = kind, .place = hit.place, .velocity = m_car.body.vel, .normal = hit.normal, .strength = hit.strength,
                         .object_kind = hit.object_kind, .vehicle = own, .other_vehicle = hit.vehicle, .object = hit.object});
        };
        const WheelReport& wheels = m_wheels.report();
        if (m_thing_hit.strength > HIT) {
            send(RideEventKind::VEHICLE_HIT_THING, m_thing_hit);
        }
        if (m_car_hit.strength > HIT) {
            send(RideEventKind::VEHICLES_CRASH, m_car_hit);
        }
        if (wheels.landing > LANDING) {
            send(RideEventKind::VEHICLE_LANDS, {.strength = wheels.landing, .place = wheels.landing_place, .normal = m_car.ground_normal});
        }
        if (wheels.slide > 0) {
            m_ride.send({.kind = RideEventKind::TIRES_SLIDE, .place = wheels.slide_place, .velocity = m_car.body.vel, .normal = m_car.ground_normal,
                         .surface = wheels.surface, .strength = wheels.slide, .vehicle = own});
        }
    }

    VehicleId ownId() const {
        const std::vector<VehicleId>& order = m_ride.world.race.traffic;
        const auto place = static_cast<std::size_t>(m_car.order);
        return m_car.order >= 0 && place < order.size() ? order[place] : VehicleId();
    }

    Ride& m_ride;
    Vehicle& m_car;
    CarMotion& m_motion;
    CarTuning m_tuning;
    CarBody m_body;
    CarWheels m_wheels;
    CarControls m_controls;
    float m_gravity;
    float m_reach;
    CarHit m_thing_hit;
    CarHit m_car_hit;
};

}  // namespace

void moveCar(Ride& ride, Vehicle& car, const CarControls& controls) {
    Body& body = car.body;
    body.pos = body.pos_next;
    body.euler = body.euler_next;
    body.axes = body.axes_next;
    body.quat = body.quat_next;
    CarStep(ride, car, controls).run();
}

bool isWholeBody(const Vehicle& car) {
    constexpr float FARTHEST = 1e5f, FASTEST = 1e4f, HARDEST = 1e9f;
    const Body& body = car.body;
    const Quat& quat = body.quat_next;
    const float length = quat.x * quat.x + quat.y * quat.y + quat.z * quat.z + quat.w * quat.w;
    return isWithin(body.pos, FARTHEST) && isWithin(body.pos_next, FARTHEST) && isWithin(body.vel, FASTEST) && isWithin(body.vel_next, FASTEST) &&
           isWithin(body.ang_vel_next, FASTEST) && isWithin(body.impulse, HARDEST) && isWithin(body.ang_impulse, HARDEST) && isWithin(length - 1, 0.01f) &&
           isAlong(body.axes_next, quat) && isWithin(car.length, 1000) &&
           isWithin(car.width, 1000) && isWithin(car.height, 1000) && isWithin(car.wheelbase, 1000);
}

bool isWhole(const CarMotion& motion) {
    const auto isTime = [](float seconds) { return seconds >= 0 && seconds < 1e6f; };
    return isWithin(motion.steer_angle, 2) && motion.wheels_down >= 0 && motion.wheels_down <= 4 && isWithin(motion.slide, 1e4f) && isTime(motion.air_seconds) &&
           isTime(motion.still_seconds) && isTime(motion.helpless_seconds) && motion.righting >= 0 && motion.righting <= 1;
}
