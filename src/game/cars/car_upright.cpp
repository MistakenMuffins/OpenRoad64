#include "game/cars/car_upright.hpp"

#include <cmath>

#include "game/core/angles.hpp"
#include "game/core/numbers.hpp"

namespace {

constexpr float WAITS = 2.5f;     // seconds
constexpr float TURN_TIME = 0.8f;
constexpr float LIES = 0.75f;     // Axes::z.z below which it lies: 41 degrees over. A lorry can balance on an edge of its side
constexpr float STEEP = 0.5f;     // Triangle normals' z below which nothing can stand there
constexpr float SLOW = 2;         // metres a second
constexpr float JAMMED = 0.35f;   // metres deep in something
constexpr float LONGEST_FALL = 6;  // seconds: enough for 300 metres

// The ground below a place, in metres, with its normal.
bool findGroundAt(const Ride& ride, const Vec3f& place, float above, Vec3f& ground, Vec3f& normal) {
    GroundPoint point;
    point.x = place.x * GROUND_UNITS_PER_METRE;
    point.y = place.y * GROUND_UNITS_PER_METRE;
    point.z = (place.z + above) * GROUND_UNITS_PER_METRE;
    const bool is_found = RR_objUpdateGround(ride.ground, point);
    ground = {place.x, place.y, point.z / GROUND_UNITS_PER_METRE};
    normal = point.now.normal;
    return is_found;
}

// On its wheels on ground with this normal, with its front to where it points now.
Quat standing(const CarBody& car, const Vec3f& normal) {
    Vec3f front = RR_vec3Reject(car.axes.x, normal);
    if (RR_vec3LengthSq(front) < 0.05f) {
        front = RR_vec3Reject(car.axes.z, normal);  // it stands on its nose or its tail
    }
    const float heading = RR_atan2Fast(front.y, front.x);
    const Vec3f level_front = {consoleCos(heading), consoleSin(heading), 0};
    const Vec3f level_left = {-level_front.y, level_front.x, 0};
    const float pitch = -consoleAtan2(-RR_vec3Dot(normal, level_front), normal.z);
    const float roll = -consoleAtan2(RR_vec3Dot(normal, level_left), normal.z);
    return RR_eulerToQuat({roll, pitch, heading});
}

void placeOn(CarBody& car, const Vec3f& ground, const Vec3f& normal) {
    car.turnTo(standing(car, normal));
    car.middle = RR_vec3Add(ground, RR_vec3Scale(car.axes.z, car.weight_height + 0.02f));
    car.vel = {};
    car.spin = {};
}

// The nearest place around it where it can stand and no other vehicle is: in rings, further and further out.
bool putBeside(Ride& ride, const Vehicle& vehicle, CarBody& car) {
    constexpr int RINGS = 12, PLACES = 8;
    constexpr float GAP = 3, MOST_CLIMB = 8, EVEN = 0.85f;
    const Vec3f from = car.middle;
    const float reach = car.shape.half_length + car.shape.half_width;
    const NearCars others(ride, vehicle, reach + GAP * RINGS);
    for (int ring = 1; ring <= RINGS; ring++) {
        for (int i = 0; i < PLACES; i++) {
            const float angle = 2 * PI * static_cast<float>(i) / PLACES;
            const float distance = GAP * static_cast<float>(ring);
            const Vec3f place = {from.x + consoleCos(angle) * distance, from.y + consoleSin(angle) * distance, from.z};
            Vec3f ground;
            Vec3f normal;
            if (!findGroundAt(ride, place, 1, ground, normal) || normal.z < EVEN || std::fabs(ground.z - from.z) > MOST_CLIMB) {
                continue;
            }
            CarBody there = car;
            placeOn(there, ground, normal);
            if (!others.touches(there) && !NearSolids(ride, there.middle, reach).touches(there)) {
                car = there;
                return true;
            }
        }
    }
    return false;
}

// Its middle is below the ground: its nose has got into a bank that lies over lower ground, or there is no lower ground at all.
bool isBuried(const Ride& ride, const CarBody& car) {
    constexpr float DEEP = 0.3f;  // metres
    Vec3f ground;
    Vec3f normal;
    return findGroundAt(ride, car.middle, 1, ground, normal) && ground.z > car.middle.z + DEEP;
}

}  // namespace

void watchHelpless(const Ride& ride, CarMotion& motion, const CarBody& car, float depth) {
    const float seconds = ride.length.seconds;
    const bool lies = car.axes.z.z < LIES && motion.wheels_down < 4;  // on a steep hill all its wheels are down
    const bool hangs = motion.wheels_down < 2;
    // Where the world has a hole it is lifted back to the ground above each time that it has fallen through.
    const bool falls_for_ever = motion.air_seconds > LONGEST_FALL;
    // One that is buried can shake there for ever, so its speed says nothing.
    const bool is_slow = RR_vec3Length(car.vel) < SLOW;
    const bool is_helpless = depth > JAMMED || isBuried(ride, car) || falls_for_ever || (is_slow && (lies || hangs));
    if (is_helpless) {
        motion.helpless_seconds += seconds;
    } else {
        motion.helpless_seconds = RR_maxF(motion.helpless_seconds - seconds * 2, 0);
        if (motion.wheels_down == 4 && motion.helpless_seconds == 0) {
            motion.was_righted = false;
        }
    }
    if (motion.helpless_seconds > WAITS) {
        motion.righting = 0.001f;
    }
}

bool isRighted(const CarMotion& motion) { return motion.righting > 0; }

Righting rightCar(Ride& ride, const Vehicle& vehicle, const NearSolids& solids, CarBody& car, CarMotion& motion) {
    car.vel = {};
    car.spin = {};
    Vec3f ground;
    Vec3f normal;
    const bool has_ground = findGroundAt(ride, car.middle, 1, ground, normal) && normal.z > STEEP;
    const bool lies = car.axes.z.z < 0.9f;
    if (!has_ground || motion.was_righted || (!lies && motion.righting <= 0.001f)) {
        // Turning it hasn't helped, or wouldn't.
        if (!putBeside(ride, vehicle, car) && has_ground) {
            placeOn(car, ground, normal);
        }
        motion.righting = 0;
        motion.helpless_seconds = 0;
        motion.air_seconds = 0;
        motion.was_righted = false;
        return Righting::PUT_ELSEWHERE;
    }
    const float before = motion.righting;
    motion.righting = RR_minF(before + ride.length.seconds / TURN_TIME, 1);
    // The same part of what is left in each step, so it gets there at an even speed.
    car.turnTo(RR_quatNormalize(RR_quatSlerp((motion.righting - before) / (1 - before), car.quat, standing(car, normal))));
    float lift = -1e9f;
    for (const Vec3f& corner : car.shape.corners) {
        lift = RR_maxF(lift, -RR_vec3Dot(RR_vec3Sub(car.placeOf(corner), ground), normal));
    }
    for (const float end : {-1.0f, 1.0f}) {
        for (const float side : {-1.0f, 1.0f}) {
            lift = RR_maxF(lift, -RR_vec3Dot(RR_vec3Sub(car.placeOf({end * car.shape.axle, side * car.shape.wheel, 0}), ground), normal));
        }
    }
    car.middle.z += RR_clampF(lift, -0.3f, 0.6f);
    CarHit unheard;
    solids.collide(car, unheard);
    car.vel = {};
    car.spin = {};
    if (motion.righting >= 1) {
        motion.righting = 0;
        motion.helpless_seconds = 0;
        motion.air_seconds = 0;
        motion.was_righted = true;
    }
    return Righting::TURNS;
}
