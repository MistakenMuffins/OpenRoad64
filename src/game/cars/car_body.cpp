#include "game/cars/car_body.hpp"

#include <cmath>

#include "game/core/numbers.hpp"

namespace {

constexpr float FASTEST = 120;      // metres a second, falling included
constexpr float FASTEST_SPIN = 7;   // radians a second
constexpr float UPRIGHT = 0.85f;    // Axes::z.z from here on: it stands on its wheels

float limited(float length, float most) { return length > most ? most / length : 1; }

}  // namespace

// A size of 0 can only come from broken content.
CarShape::CarShape(const Vehicle& car)
    : half_length(RR_maxF(car.length, 1) * 0.5f), half_width(RR_maxF(car.width, 0.5f) * 0.5f), height(RR_maxF(car.height, 0.5f)),
      axle(RR_clampF(car.wheelbase * 0.5f, 0.3f, half_length)), wheel(half_width * 0.84f) {
    const bool has_low_front = car.kind == VehicleKind::CAR || car.kind == VehicleKind::POLICE_CAR || car.kind == VehicleKind::PICKUP_TRUCK;
    const float bumper = RR_clampF(height * 0.2f, 0.25f, 0.7f);
    const float belly = bumper * 0.75f;
    const float roof_length = half_length * (has_low_front && height < 2.5f ? 0.45f : 0.97f);
    const float roof_width = half_width * (height < 2.5f ? 0.8f : 0.97f);
    int count = 0;
    for (const float side : {-1.0f, 1.0f}) {
        for (const float end : {-1.0f, 1.0f}) {
            corners[static_cast<std::size_t>(count++)] = {end * half_length * 0.97f, side * half_width * 0.95f, bumper};
            corners[static_cast<std::size_t>(count++)] = {end * roof_length, side * roof_width, height};
        }
        corners[static_cast<std::size_t>(count++)] = {0, side * wheel, belly};
    }
}

CarShape::CarShape(float half_the_length, float half_the_width, float whole_height)
    : half_length(RR_maxF(half_the_length, 0.05f)), half_width(RR_maxF(half_the_width, 0.05f)), height(RR_maxF(whole_height, 0.1f)) {
    std::size_t count = 0;
    for (const float side : {-1.0f, 1.0f}) {
        for (const float end : {-1.0f, 1.0f}) {
            corners[count++] = {end * half_length, side * half_width, 0};
            corners[count++] = {end * half_length, side * half_width, height};
        }
        corners[count++] = {0, side * half_width, 0};
    }
}

CarBody::CarBody(const Vehicle& car, const CarTuning& tuning)
    : shape(car), mass(RR_maxF(tuning.mass, 1)), inverse_mass(1 / mass), weight_height(tuning.weight_height), quat(car.body.quat_next), axes(car.body.axes_next),
      spin(car.body.ang_vel_next) {
    middle = RR_vec3Add(car.body.pos_next, RR_vec3Scale(axes.z, weight_height));
    vel = RR_vec3Add(car.body.vel_next, RR_vec3Cross(spin, RR_vec3Sub(middle, car.body.pos_next)));
    findInertia();
}

CarBody::CarBody(const CarShape& box, float weight, const Vec3f& foot, const Quat& turn, const Vec3f& foot_vel, const Vec3f& turns)
    : shape(box), mass(weight), inverse_mass(1 / weight), weight_height(box.height * 0.5f), quat(turn), axes(RR_quatToAxes(turn)), spin(turns) {
    middle = RR_vec3Add(foot, RR_vec3Scale(axes.z, weight_height));
    vel = RR_vec3Add(foot_vel, RR_vec3Cross(spin, RR_vec3Sub(middle, foot)));
    findInertia();
}

// Of a box.
void CarBody::findInertia() {
    const float length_sq = 4 * shape.half_length * shape.half_length;
    const float width_sq = 4 * shape.half_width * shape.half_width;
    const float height_sq = shape.height * shape.height;
    m_inverse_inertia = {12 / (mass * (width_sq + height_sq)), 12 / (mass * (length_sq + height_sq)), 12 / (mass * (length_sq + width_sq))};
}

void CarBody::leaveIn(Body& body) const {
    body.quat_next = quat;
    body.axes_next = axes;
    body.euler_next = RR_axesToEuler(axes);
    body.ang_vel_next = spin;
    body.pos_next = RR_vec3Sub(middle, RR_vec3Scale(axes.z, weight_height));
    body.vel_next = velocityAt(body.pos_next);
    body.speed_next = RR_vec3Length(body.vel_next);
}

Vec3f CarBody::placeOf(const Vec3f& own) const { return RR_vec3Add(middle, RR_vec3Transform({own.x, own.y, own.z - weight_height}, axes.x, axes.y, axes.z)); }

float CarBody::easeAt(const Vec3f& place, const Vec3f& way) const {
    const Vec3f turn = along(RR_vec3Cross(RR_vec3Sub(place, middle), way));
    return inverse_mass + turn.x * turn.x * m_inverse_inertia.x + turn.y * turn.y * m_inverse_inertia.y + turn.z * turn.z * m_inverse_inertia.z;
}

void CarBody::push(const Vec3f& place, const Vec3f& impulse) {
    vel = RR_vec3Add(vel, RR_vec3Scale(impulse, inverse_mass));
    turnPush(RR_vec3Cross(RR_vec3Sub(place, middle), impulse));
}

void CarBody::turnPush(const Vec3f& ang_impulse) {
    const Vec3f own = along(ang_impulse);
    const Vec3f change = {own.x * m_inverse_inertia.x, own.y * m_inverse_inertia.y, own.z * m_inverse_inertia.z};
    spin = RR_vec3Add(spin, RR_vec3Transform(change, axes.x, axes.y, axes.z));
}

Vec3f CarBody::momentumOf(const Vec3f& own_spin) const {
    const Vec3f own = along(own_spin);
    return RR_vec3Transform({own.x / m_inverse_inertia.x, own.y / m_inverse_inertia.y, own.z / m_inverse_inertia.z}, axes.x, axes.y, axes.z);
}

void CarBody::limitSpeed() {
    vel = RR_vec3Scale(vel, limited(RR_vec3Length(vel), FASTEST));
    spin = RR_vec3Scale(spin, limited(RR_vec3Length(spin), FASTEST_SPIN));
}

void CarBody::move(float seconds) {
    limitSpeed();
    middle = RR_vec3Add(middle, RR_vec3Scale(vel, seconds));
    const Vec3f half_turn = RR_vec3Scale(spin, seconds * 0.5f);
    turnTo(RR_quatNormalize(RR_quatAdd(RR_quatMul({half_turn.x, half_turn.y, half_turn.z, 0}, quat), quat)));
}

void CarBody::turnTo(const Quat& rotation) {
    quat = rotation;
    axes = RR_quatToAxes(quat);
}

namespace {

// Lying on its side or its roof: seen from above, how far it reaches along a level direction.
float reachAlong(const CarShape& shape, const Axes& axes, const Vec3f& way) {
    return std::fabs(RR_vec3Dot(axes.x, way)) * shape.half_length + std::fabs(RR_vec3Dot(axes.y, way)) * shape.half_width +
           std::fabs(RR_vec3Dot(axes.z, way)) * shape.height * 0.5f;
}

// Its front as seen from above. If that points up or down, its roof or its floor does.
Vec3f levelFront(const Axes& axes) {
    Vec3f front = {axes.x.x, axes.x.y, 0};
    if (RR_vec3LengthSq(front) < 0.05f) {
        front = {axes.z.x, axes.z.y, 0};
    }
    RR_vec3Normalize(front);
    return front;
}

}  // namespace

Wall freeCarBox(const Vehicle& car, const Vec3f& pos, const Axes& axes) {
    const bool is_upright = axes.z.z >= UPRIGHT;
    const CarShape shape(car);
    Vec3f front = axes.x;
    Vec3f left = axes.y;
    Vec3f floor = pos;
    float half_length = car.length * 0.5f;
    float half_width = car.width * 0.5f;
    float height = car.height;
    if (!is_upright) {
        front = levelFront(axes);
        left = {-front.y, front.x, 0};
        half_length = reachAlong(shape, axes, front);
        half_width = reachAlong(shape, axes, left);
        const float half_height = reachAlong(shape, axes, {0, 0, 1});
        floor = RR_vec3Add(floor, RR_vec3Scale(axes.z, shape.height * 0.5f));
        floor.z -= half_height;
        height = half_height * 2;
    }
    const Vec3f right = {floor.x - half_width * left.x, floor.y - half_width * left.y, floor.z};
    Wall box;
    box.kind = WallKind::BOX;
    box.a = {right.x - half_length * front.x, right.y - half_length * front.y, right.z};
    box.b = {right.x + half_length * front.x, right.y + half_length * front.y, right.z};
    box.height = height;
    box.thickness = half_width * 2;
    return box;
}

float topOf(const Vehicle& vehicle) {
    if (!vehicle.is_free || vehicle.body.axes.z.z >= UPRIGHT) {
        return vehicle.height;
    }
    const Wall box = freeCarBox(vehicle, vehicle.body.pos, vehicle.body.axes);
    return box.a.z + box.height - vehicle.body.pos.z;
}

void pushCar(Vehicle& car, const Vec3f& place, const Vec3f& impulse) {
    const Vec3f middle = RR_vec3Add(car.body.pos_next, RR_vec3Scale(car.body.axes_next.z, tuningOf(car).weight_height));
    car.body.impulse = RR_vec3Add(car.body.impulse, impulse);
    car.body.ang_impulse = RR_vec3Add(car.body.ang_impulse, RR_vec3Cross(RR_vec3Sub(place, middle), impulse));
}
