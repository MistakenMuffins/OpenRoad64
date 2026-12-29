#include "game/cars/car_physics.hpp"

#include <cmath>

#include "game/cars/car_tuning.hpp"
#include "game/core/angles.hpp"
#include "game/core/numbers.hpp"
#include "game/traffic/traffic.hpp"

// To begin with: no weight and no sliding, only wheels that roll where they point.
void moveCar(Ride& ride, Vehicle& car, const CarControls& controls) {
    constexpr float ROLLS_OUT = 0.5f;
    const CarTuning tuning = tuningOf(car);
    const float seconds = ride.length.seconds;
    Body& body = car.body;
    body.pos = body.pos_next;
    body.euler = body.euler_next;
    body.axes = body.axes_next;
    body.quat = body.quat_next;

    // Along its own front, below 0: backwards.
    float speed = RR_vec3Dot(body.vel, body.axes.x);
    const float wanted = controls.reverses ? -tuning.fastest_back : tuning.fastest;
    if (controls.throttle > 0) {
        const float more = tuning.acceleration * controls.throttle * seconds;
        speed = wanted > speed ? RR_minF(speed + more, wanted) : RR_maxF(speed - more, wanted);
    }
    const float less = (ROLLS_OUT + tuning.braking * RR_maxF(controls.brake, controls.has_handbrake ? 1.0f : 0.0f)) * seconds;
    speed = speed > 0 ? RR_maxF(speed - less, 0) : RR_minF(speed + less, 0);

    CarMotion& motion = car.state.motion;
    motion.controls = controls;
    motion.steer_angle = -controls.steer * tuning.most_steer / (1 + std::fabs(speed) * 0.08f);
    body.euler_next = body.euler;
    body.euler_next.z = RR_angleWrap(body.euler.z + speed * motion.steer_angle / car.wheelbase * seconds);
    body.vel = RR_vec3Scale({consoleCos(body.euler_next.z), consoleSin(body.euler_next.z), 0}, speed);
    body.vel_next = body.vel;
    body.speed = body.speed_next = std::fabs(speed);
    body.pos_next = RR_vec3Add(body.pos, RR_vec3Scale(body.vel, seconds));
    RR_trafficFollowGround(ride, car);
    RR_bodyStepDelta(body);
    RR_bodyClearForces(body);
    RR_bodyClearImpulses(body);
    car.level_side = {-consoleSin(body.euler_next.z), consoleCos(body.euler_next.z), 0};
}
