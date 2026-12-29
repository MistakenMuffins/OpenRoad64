#include "game/cars/car_wheels.hpp"

#include <cmath>

#include "game/core/angles.hpp"
#include "game/core/numbers.hpp"

namespace {

constexpr float DAMPING = 0.55f;       // of the springs: 1 wouldn't swing at all
constexpr float TRAVEL = 0.16f;        // metres that a spring gives way under more than its usual load; then the wheel hits the body
constexpr float STEEP = 0.5f;          // ground whose normal points up less than this is a wall
constexpr float LEDGE = 0.9f;          // metres: what is that much higher under a wheel is no hill, but something to run into
constexpr float SEARCH_ABOVE = 1.5f;      // metres over a wheel or a corner from where on ground counts as below it
constexpr float MOST_SHIFT = 0.3f;     // metres in one part of a step
constexpr float SOFT_GROUND = 0.5f;    // the part of a surface's drag on bikes that a car has
constexpr float MOST_DRAG = 0.5f;      // of its engine's acceleration that this takes: or a truck in shallow water would never get out
constexpr float LEAN = 0.5f;           // how high the tires push, as a part of the height of its weight: lower down it would lean more
constexpr float REAR_GRIP = 1.08f;     // so the front slides first, and the car goes wide instead of turning round
constexpr float LOCKED_GRIP = 0.75f;   // a wheel that doesn't turn, by the handbrake
constexpr float BRAKES_IN_BENDS = 0.8f;  // how much of the grip to the side the brakes take
constexpr float BODY_FRICTION = 0.45f;
constexpr float BELLY_FRICTION = 0.1f;  // the same while it is on its wheels: or it would get stuck on every edge that its belly touches
constexpr float BODY_BOUNCE = 0.15f;
constexpr float LONG_JUMP = 0.25f;     // seconds in the air after which wheels don't only roll on

// Sliding sideways the tires hold less and less: from the first of these on, as the tangent of the angle between where they point and
// where they go, and at the second one only this part.
constexpr float HOLDS = 0.18f, SLIDES = 0.8f, SLIDING_GRIP = 0.72f;

constexpr float SLIDE_HEARD = 1.5f;  // metres a second

// What one push can take away of a speed along `way`.
float pushToStop(const CarBody& car, const Vec3f& place, const Vec3f& way, float speed) { return speed / car.easeAt(place, way); }

}  // namespace

float mostSteerAt(const Vehicle& car, const CarTuning& tuning, float speed) {
    constexpr float MORE = 0.05f;  // radians: the tires hold best at a small angle
    return RR_minF(tuning.most_steer, car.wheelbase * tuning.grip / RR_maxF(speed * speed, 1) + MORE);
}

CarWheels::CarWheels(const Ride& ride, const CarTuning& tuning, const CarControls& controls)
    : m_ride(ride), m_tuning(tuning), m_controls(controls), m_gravity(RR_maxF(ride.tuning().gravity, 1)) {}

bool CarWheels::findGround(GroundPoint& point, const Vec3f& place, float above) const {
    point.x = place.x * GROUND_UNITS_PER_METRE;
    point.y = place.y * GROUND_UNITS_PER_METRE;
    point.z = (place.z + above) * GROUND_UNITS_PER_METRE;
    return RR_objUpdateGround(m_ride.ground, point);
}

// Ground that is as good as a wall, and the end of the world.
void CarWheels::hitSteepGround(CarBody& car, const Vec3f& place, const Vec3f& normal, float depth) {
    const float speed = -RR_vec3Dot(car.velocityAt(place), normal);
    if (speed > 0) {
        car.push(place, RR_vec3Scale(normal, pushToStop(car, place, normal, speed)));
        if (speed > m_report.landing) {
            m_report.landing = speed;
            m_report.landing_place = place;
        }
    }
    car.middle = RR_vec3Add(car.middle, RR_vec3Scale(normal, RR_clampF(depth, 0, MOST_SHIFT)));
}

void CarWheels::spring(CarBody& car, int wheel, float air_seconds, float seconds, Axle& axle) {
    const float end = wheel < 2 ? 1.0f : -1.0f;
    const float side = wheel % 2 == 0 ? 1.0f : -1.0f;
    const Vec3f place = car.placeOf({end * car.shape.axle, side * car.shape.wheel, 0});
    GroundPoint& point = m_points[static_cast<std::size_t>(wheel)];
    const bool is_found = findGround(point, place, SEARCH_ABOVE);
    const float height = is_found ? point.z / GROUND_UNITS_PER_METRE - place.z : 0;
    const Vec3f& normal = point.now.normal;
    if (!is_found || height > LEDGE) {
        // Back to where it came from: the other wheels still have ground.
        Vec3f back = {car.middle.x - place.x, car.middle.y - place.y, 0};
        RR_vec3Normalize(back);
        hitSteepGround(car, place, back, 0.1f);
        return;
    }
    const float depth = height * normal.z;
    if (normal.z < STEEP) {
        if (depth > 0) {
            hitSteepGround(car, place, normal, depth);
        }
        return;
    }
    // With its usual load a spring is pressed together so far that the wheel just stands on the ground.
    const float swing = 2 * PI * m_tuning.spring_rate;
    const float usual = m_gravity / (swing * swing);
    const float pressed = depth + usual;
    if (pressed <= 0 || car.axes.z.z < STEEP) {
        return;
    }
    const float speed = RR_vec3Dot(car.velocityAt(place), normal);
    if (air_seconds > LONG_JUMP && -speed > m_report.landing) {
        m_report.landing = -speed;
        m_report.landing_place = place;
    }
    float push = car.mass * 0.25f * (swing * swing * pressed - 2 * DAMPING * swing * speed) * seconds;
    push = RR_maxF(push, 0);
    if (depth > TRAVEL) {
        push = RR_maxF(push, pushToStop(car, place, normal, -speed));
        car.middle = RR_vec3Add(car.middle, RR_vec3Scale(normal, RR_minF((depth - TRAVEL) * 0.5f, MOST_SHIFT)));
    }
    car.push(place, RR_vec3Scale(normal, push));
    m_report.touching++;
    m_report.normal = RR_vec3Add(m_report.normal, normal);
    axle.load += push;
    axle.side += push * side * car.shape.wheel;
    axle.normal = RR_vec3Add(axle.normal, normal);
    axle.surface = point.now.surface;
}

// Both tires of an axle as one, where their load is.
void CarWheels::grip(CarBody& car, const Axle& axle, bool is_front, float steer_angle) {
    if (!(axle.load > 0)) {
        return;
    }
    Vec3f normal = axle.normal;
    RR_vec3Normalize(normal);
    Vec3f forward = car.axes.x;
    if (is_front && steer_angle != 0) {
        forward = RR_vec3Add(RR_vec3Scale(car.axes.x, consoleCos(steer_angle)), RR_vec3Scale(car.axes.y, consoleSin(steer_angle)));
    }
    forward = RR_vec3Reject(forward, normal);
    RR_vec3Normalize(forward);
    const Vec3f left = RR_vec3Cross(normal, forward);
    const Vec3f place =
        car.placeOf({is_front ? car.shape.axle : -car.shape.axle, axle.side / axle.load, m_tuning.weight_height * (1 - LEAN)});
    const Vec3f vel = car.velocityAt(place);
    const float ahead = RR_vec3Dot(vel, forward);
    const float aside = RR_vec3Dot(vel, left);

    const SurfaceTuning& surface = m_ride.tuning().surfaces[axle.surface];
    const float hold = gripOn(m_ride.tuning().surfaces, axle.surface);
    const float load = axle.load / m_gravity;  // so times a number of CarTuning it is a push
    const float slip = std::fabs(aside) / RR_maxF(std::fabs(ahead), 3);
    const float sliding = RR_clampF((slip - HOLDS) / (SLIDES - HOLDS), 0, 1);
    const float side_limit = load * m_tuning.grip * hold * (is_front ? 1 : REAR_GRIP) * (1 - sliding * (1 - SLIDING_GRIP));
    const float brake_limit = load * m_tuning.braking * hold;

    if (!is_front && m_controls.has_handbrake) {
        // Locked, it only rubs against wherever it goes.
        Vec3f way = RR_vec3Reject(vel, normal);
        const float speed = RR_vec3Normalize(way);
        if (speed > 0) {
            car.push(place, RR_vec3Scale(way, -RR_minF(pushToStop(car, place, way, speed), brake_limit * LOCKED_GRIP)));
        }
        if (speed > SLIDE_HEARD && speed > m_report.slide) {
            m_report.slide = speed;
            m_report.slide_place = place;
        }
        m_report.surface = axle.surface;
        return;
    }

    // The race's gravity is twice the real one, as its bikes jump better with that. A car would hardly get up a hill with it, and
    // would slide off a road that leans to the side, so its engine, its brakes and its tires are stronger there.
    constexpr float HILL_HELP = 0.85f;
    const float hill = m_gravity * std::fabs(forward.z) * HILL_HELP;
    const bool goes_up = forward.z * ahead >= 0;
    // Along: the engine, or the brake. Against its direction the pedal brakes first.
    constexpr float NEARLY_STANDS = 0.5f;
    const float wanted_way = m_controls.reverses ? -1.0f : 1.0f;
    const bool is_turning_back = m_controls.throttle > 0 && ahead * wanted_way < -NEARLY_STANDS;
    const float brake = RR_maxF(m_controls.brake, is_turning_back ? m_controls.throttle : 0);
    float drive = 0;
    if (m_controls.throttle > 0 && !is_turning_back) {
        const float left_of_back = m_controls.reverses ? RR_clampF(m_tuning.fastest_back - std::fabs(ahead), 0, 1) : 1;
        const bool pulls_up = forward.z * wanted_way > 0;
        drive = RR_minF(load * (m_tuning.acceleration + (pulls_up ? hill : 0)) * m_controls.throttle * left_of_back, load * (m_tuning.braking + hill) * hold);
    }
    const float soft_drag = RR_minF(surface.roll_drag * m_gravity * SOFT_GROUND, m_tuning.acceleration * MOST_DRAG);
    const float drag = load * (ROLLS_OUT + soft_drag);
    const float slow_down = RR_minF(drag + brake * (brake_limit + (goes_up ? 0 : load * hill * hold)), pushToStop(car, place, forward, std::fabs(ahead)));
    const float along = drive * wanted_way - (ahead > 0 ? slow_down : -slow_down);

    // To the side: as much as it takes to roll straight on, as far as the tires hold.
    const float used = RR_minF(std::fabs(along) / brake_limit, 1) * BRAKES_IN_BENDS;
    const float side_left = side_limit * std::sqrt(1 - used * used);
    const float needed = pushToStop(car, place, left, -aside);
    const float side_hill = needed * left.z > 0 ? load * m_gravity * std::fabs(left.z) * HILL_HELP * hold : 0;
    const float to_side = RR_clampF(needed, -side_left - side_hill, side_left + side_hill);
    car.push(place, RR_vec3Add(RR_vec3Scale(forward, along), RR_vec3Scale(left, to_side)));

    m_report.surface = axle.surface;
    if (slip > HOLDS && std::fabs(aside) > SLIDE_HEARD && std::fabs(aside) > m_report.slide) {
        m_report.slide = std::fabs(aside);
        m_report.slide_place = place;
    }
}

// The bumpers, the belly and the roof.
void CarWheels::scrape(CarBody& car) {
    const float friction = m_report.touching >= 2 ? BELLY_FRICTION : BODY_FRICTION;
    for (std::size_t i = 0; i < car.shape.corners.size(); i++) {
        const Vec3f place = car.placeOf(car.shape.corners[i]);
        GroundPoint& point = m_corner_points[i];
        if (!findGround(point, place, SEARCH_ABOVE)) {
            continue;
        }
        const Vec3f& normal = point.now.normal;
        const float height = point.z / GROUND_UNITS_PER_METRE - place.z;
        const float depth = height * normal.z;
        if (!(depth > 0) || (height > LEDGE && normal.z >= STEEP)) {
            continue;
        }
        const float speed = -RR_vec3Dot(car.velocityAt(place), normal);
        if (speed > 0) {
            const float push = pushToStop(car, place, normal, speed) * (speed > 1 ? 1 + BODY_BOUNCE : 1);
            car.push(place, RR_vec3Scale(normal, push));
            Vec3f way = RR_vec3Reject(car.velocityAt(place), normal);
            const float slides = RR_vec3Normalize(way);
            if (slides > 0) {
                car.push(place, RR_vec3Scale(way, -RR_minF(push * friction, pushToStop(car, place, way, slides))));
            }
            if (speed > m_report.landing) {
                m_report.landing = speed;
                m_report.landing_place = place;
            }
        }
        car.middle = RR_vec3Add(car.middle, RR_vec3Scale(normal, RR_minF(depth * 0.4f, MOST_SHIFT)));
    }
}

void CarWheels::push(CarBody& car, float steer_angle, float air_seconds, float seconds) {
    m_report.touching = 0;
    m_report.normal = {};
    std::array<Axle, 2> axles;
    float lowest = 1e9f;
    int without = 0;
    for (int wheel = 0; wheel < COUNT; wheel++) {
        // All of it below the ground, or none anywhere: that is no ledge that it runs into.
        const float end = wheel < 2 ? 1.0f : -1.0f;
        const float side = wheel % 2 == 0 ? 1.0f : -1.0f;
        const Vec3f place = car.placeOf({end * car.shape.axle, side * car.shape.wheel, 0});
        GroundPoint& point = m_points[static_cast<std::size_t>(wheel)];
        if (findGround(point, place, SEARCH_ABOVE)) {
            lowest = RR_minF(lowest, point.z / GROUND_UNITS_PER_METRE - place.z);
        } else {
            without++;
        }
    }
    m_report.is_off_world = without == COUNT;
    if (m_report.is_off_world) {
        return;
    }
    if (without == 0 && lowest > LEDGE) {
        car.middle.z += lowest;
        car.vel.z = RR_maxF(car.vel.z, 0);
    }
    for (int wheel = 0; wheel < COUNT; wheel++) {
        spring(car, wheel, air_seconds, seconds, axles[wheel < 2 ? 0 : 1]);
    }
    grip(car, axles[0], true, steer_angle);
    grip(car, axles[1], false, 0);
    Vec3f ground = m_report.normal;
    RR_vec3Normalize(ground);
    // On its wheels, on even ground, nothing else of it can be near the ground.
    const float evenness = RR_minF(RR_minF(RR_vec3Dot(m_points[0].now.normal, m_points[2].now.normal), RR_vec3Dot(m_points[0].now.normal, m_points[1].now.normal)),
                                   RR_vec3Dot(m_points[1].now.normal, m_points[3].now.normal));
    if (m_report.touching < COUNT || evenness < 0.99f || RR_vec3Dot(car.axes.z, ground) < 0.97f) {
        scrape(car);
    }
}
