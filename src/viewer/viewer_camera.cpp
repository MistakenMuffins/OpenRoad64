#include "viewer_camera.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace {

constexpr float PI = std::numbers::pi_v<float>;
constexpr float TILT_LIMIT = PI / 2 - 0.02f;  // straight up has no heading
constexpr float TURN_SPEED = 1.8f;            // radians a second, with a key held
constexpr float SLOW_TURN = 0.5f;             // of a model by itself

constexpr float START_HEADING = -0.9f;  // from the front right, a little from above
constexpr float START_TILT = 0.4f;
constexpr float ZOOM_STEP = 1.15f;
constexpr float ZOOM_SPEED = 8;  // steps a second
constexpr float MOVE_SPEED = 0.6f;
constexpr float ORBIT_ANGLE = 30;  // of view, in degrees
constexpr float ORBIT_DISTANCE = 2.2f;  // in sizes of the model

float wrapped(float angle) { return std::remainder(angle, 2 * PI); }

Vec3f direction(float heading, float tilt) {
    return {std::cos(heading) * std::cos(tilt), std::sin(heading) * std::cos(tilt), std::sin(tilt)};
}

}  // namespace

float modelSize(const Model& model) {
    const float size = std::hypot(model.highest.x - model.lowest.x, model.highest.y - model.lowest.y, model.highest.z - model.lowest.z);
    return std::max(size, 0.01f);
}

// --- Around a model ---

OrbitCamera::OrbitCamera() : heading(START_HEADING), tilt(START_TILT) {}

void OrbitCamera::turnBy(float heading_change, float tilt_change) {
    turns_by_itself = false;
    heading = wrapped(heading + heading_change);
    tilt = std::clamp(tilt + tilt_change, -TILT_LIMIT, TILT_LIMIT);
}

void OrbitCamera::moveBy(float across_change, float up_change) {
    // A height of the view, where the model is.
    const float height = 2 * std::tan(ORBIT_ANGLE / 360 * PI) * ORBIT_DISTANCE / zoom;
    across = std::clamp(across + across_change * height, -2.0f, 2.0f);
    up = std::clamp(up + up_change * height, -2.0f, 2.0f);
}

void OrbitCamera::zoomBy(float steps) { zoom = std::clamp(zoom * std::pow(ZOOM_STEP, steps), 0.05f, 20.0f); }

void OrbitCamera::update(float seconds, const CameraPush& push, bool moves) {
    if (push.across != 0 || push.ahead != 0) {
        if (moves) {
            moveBy(push.across * MOVE_SPEED * seconds, push.ahead * MOVE_SPEED * seconds);
        } else {
            turnBy(-push.across * TURN_SPEED * seconds, -push.ahead * TURN_SPEED * seconds);
        }
    } else if (turns_by_itself) {
        heading = wrapped(heading + SLOW_TURN * seconds);
    }
    if (push.up != 0) {
        zoomBy(push.up * ZOOM_SPEED * seconds);
    }
}

Camera OrbitCamera::look(const Model& model) const {
    const float size = modelSize(model);
    const float distance = size * ORBIT_DISTANCE / zoom;
    const Vec3f away = direction(heading, tilt);
    const Vec3f right = {-std::sin(heading), std::cos(heading), 0};
    const Vec3f top = {-std::cos(heading) * std::sin(tilt), -std::sin(heading) * std::sin(tilt), std::cos(tilt)};
    // The camera moves the other way, so that the model follows the hand.
    const auto target = [&](float low, float high, float right_part, float top_part) {
        return (low + high) / 2 - (right_part * across + top_part * up) * size;
    };
    const Vec3d middle = {target(model.lowest.x, model.highest.x, right.x, top.x), target(model.lowest.y, model.highest.y, right.y, top.y),
                          target(model.lowest.z, model.highest.z, right.z, top.z)};
    Camera camera;
    camera.eye = {middle.x + away.x * distance, middle.y + away.y * distance, middle.z + away.z * distance};
    camera.forward = {-away.x, -away.y, -away.z};
    camera.view_angle = ORBIT_ANGLE;
    camera.stretch = 1;
    camera.near_limit = std::max(distance * 0.02f, 0.001f);
    camera.far_limit = 0;
    return camera;
}

// --- Through the world ---

void FlyCamera::turnBy(float heading_change, float tilt_change) {
    heading = wrapped(heading + heading_change);
    tilt = std::clamp(tilt + tilt_change, -TILT_LIMIT, TILT_LIMIT);
}

void FlyCamera::changeSpeed(int direction_of_change) { speed = std::clamp(speed + direction_of_change, 0, SPEED_COUNT - 1); }

void FlyCamera::update(float seconds, const CameraPush& push) {
    turnBy(push.turn * TURN_SPEED * seconds, push.tilt * TURN_SPEED * seconds);
    // Two keys at once aren't faster than one.
    const float length = std::max(std::hypot(push.across, push.ahead, push.up), 1.0f);
    const float way = SPEEDS[speed] * (push.is_fast ? FAST : 1) * seconds / length;
    const Vec3f ahead = direction(heading, tilt);
    eye.x += (ahead.x * push.ahead + std::sin(heading) * push.across) * way;
    eye.y += (ahead.y * push.ahead - std::cos(heading) * push.across) * way;
    eye.z += (ahead.z * push.ahead + push.up) * way;
}

void FlyCamera::goTo(const WorldMap& world, const TrackPlace& place) {
    constexpr float BEHIND = 12;
    constexpr float ABOVE = 4;
    heading = place.heading;
    tilt = -0.12f;
    const float ground = groundHeight(world, place.x, place.y).value_or(0);
    eye = {place.x - std::cos(heading) * BEHIND, place.y - std::sin(heading) * BEHIND, ground + ABOVE};
    // Uphill the ground behind is lower, but downhill the camera would be in it.
    if (const auto below = groundHeight(world, static_cast<float>(eye.x), static_cast<float>(eye.y)); below && *below < ground + 50) {
        eye.z = std::max<double>(eye.z, *below + 1.5f);
    }
}

Camera FlyCamera::look() const {
    Camera camera;
    camera.eye = eye;
    camera.forward = direction(heading, tilt);
    return camera;
}

std::optional<float> groundHeight(const WorldMap& world, float x, float y) {
    std::optional<float> highest;
    const float half = static_cast<float>(world.cell_size) / GROUND_UNITS_PER_METRE / 2;
    for (const WorldCell& cell : world.cells) {
        const float from_x = x - cell.middle.x;
        const float from_y = y - cell.middle.y;
        if (!cell.exists || std::abs(from_x) > half || std::abs(from_y) > half) {
            continue;
        }
        const auto& vertices = cell.mesh.vertices;
        const auto& indices = cell.mesh.indices;
        for (std::size_t i = 0; i + 2 < indices.size(); i += 3) {
            const Vec3f& a = vertices[indices[i]].position;
            const Vec3f& b = vertices[indices[i + 1]].position;
            const Vec3f& c = vertices[indices[i + 2]].position;
            const float area = (b.x - a.x) * (c.y - a.y) - (c.x - a.x) * (b.y - a.y);
            if (std::abs(area) < 1e-6f) {
                continue;  // upright
            }
            // How much of each corner is in the place.
            const float of_b = ((from_x - a.x) * (c.y - a.y) - (c.x - a.x) * (from_y - a.y)) / area;
            const float of_c = ((b.x - a.x) * (from_y - a.y) - (from_x - a.x) * (b.y - a.y)) / area;
            if (of_b < 0 || of_c < 0 || of_b + of_c > 1) {
                continue;
            }
            const float height = cell.middle.z + a.z + (b.z - a.z) * of_b + (c.z - a.z) * of_c;
            highest = std::max(highest.value_or(height), height);
        }
    }
    return highest;
}
