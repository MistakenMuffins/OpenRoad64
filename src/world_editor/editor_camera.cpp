#include "editor_camera.hpp"

#include <algorithm>
#include <cmath>

#include "game/core/angles.hpp"

namespace {

constexpr float NEAR_LIMIT = 0.3f, NEAREST = 2, FARTHEST = 6000;
constexpr float RADIANS_EACH_UNIT = 0.005f;

float halfHeight() { return std::tan(EditorCamera::VIEW_ANGLE * PI / 360); }  // of what it sees a metre ahead

struct Sides {
    Vec3f right, up;
};
Sides sidesOf(const Vec3f& ahead, float heading) {
    const Vec3f right = {std::sin(heading), -std::cos(heading), 0};
    return {right, RR_vec3Cross(right, ahead)};
}

}  // namespace

Vec3f EditorCamera::ahead() const { return {std::cos(m_heading) * std::cos(m_pitch), std::sin(m_heading) * std::cos(m_pitch), std::sin(m_pitch)}; }

Vec3f EditorCamera::focus() const { return RR_vec3Add(m_eye, RR_vec3Scale(ahead(), m_distance)); }

Camera EditorCamera::camera() const {
    Camera camera;
    camera.eye = {m_eye.x, m_eye.y, m_eye.z};
    camera.forward = ahead();
    camera.up = sidesOf(camera.forward, m_heading).up;
    camera.view_angle = VIEW_ANGLE;
    camera.near_limit = NEAR_LIMIT;
    camera.far_limit = 0;
    camera.stretch = 1;
    return camera;
}

void EditorCamera::lookFrom(const Vec3f& focus, float distance, float heading, float pitch) {
    m_heading = heading;
    m_pitch = std::clamp(pitch, -STEEPEST, STEEPEST);
    m_distance = std::clamp(distance, NEAREST, FARTHEST);
    m_eye = RR_vec3Sub(focus, RR_vec3Scale(ahead(), m_distance));
}

void EditorCamera::frame(const Vec3f& focus, float size) {
    constexpr float ROOM = 1.6f;
    lookFrom(focus, std::max(size, 1.0f) * ROOM / (2 * halfHeight()), m_heading, m_pitch);
}

void EditorCamera::turnTo(float heading, float pitch) { lookFrom(focus(), m_distance, heading, pitch); }

void EditorCamera::turn(float across, float up) {
    m_heading = std::remainder(m_heading - across * RADIANS_EACH_UNIT, 2 * PI);
    m_pitch = std::clamp(m_pitch - up * RADIANS_EACH_UNIT, -STEEPEST, STEEPEST);
}

void EditorCamera::orbit(float across, float up) {
    const Vec3f middle = focus();
    turn(across, up);
    lookFrom(middle, m_distance, m_heading, m_pitch);
}

void EditorCamera::look(float across, float up) { turn(across, up); }

void EditorCamera::pan(float across, float up) {
    const Sides sides = sidesOf(ahead(), m_heading);
    const float metres = m_distance * 2 * halfHeight() / m_area.h;
    m_eye = RR_vec3Add(m_eye, RR_vec3Add(RR_vec3Scale(sides.right, -across * metres), RR_vec3Scale(sides.up, up * metres)));
}

// Right before the focus it takes that along, or one would be stuck there.
void EditorCamera::zoom(float steps) {
    constexpr float EACH = 0.85f;
    const float wanted = m_distance * std::pow(EACH, steps);
    m_eye = RR_vec3Add(m_eye, RR_vec3Scale(ahead(), m_distance - std::min(wanted, FARTHEST)));
    m_distance = std::clamp(wanted, NEAREST, FARTHEST);
}

void EditorCamera::fly(const FlyPush& push, float speed, float seconds) {
    constexpr float FAST = 5;
    const Vec3f right = sidesOf(ahead(), m_heading).right;
    Vec3f way = RR_vec3Add(RR_vec3Scale(right, push.right), RR_vec3Scale(ahead(), push.ahead));
    way.z += push.up;
    const float length = std::max(RR_vec3Length(way), 1.0f);  // two keys at once aren't faster than one
    m_eye = RR_vec3Add(m_eye, RR_vec3Scale(way, speed * (push.is_fast ? FAST : 1) * seconds / length));
}

ViewRay EditorCamera::rayThrough(SDL_FPoint point) const {
    const Vec3f forward = ahead();
    const Sides sides = sidesOf(forward, m_heading);
    const float half = halfHeight() / (m_area.h / 2);  // of a layout unit, a metre ahead
    const float x = (point.x - m_area.x - m_area.w / 2) * half;
    const float y = (m_area.y + m_area.h / 2 - point.y) * half;
    Vec3f ray = RR_vec3Add(forward, RR_vec3Add(RR_vec3Scale(sides.right, x), RR_vec3Scale(sides.up, y)));
    RR_vec3Normalize(ray);
    return {m_eye, ray};
}

std::optional<SDL_FPoint> EditorCamera::onScreen(const Vec3f& place) const {
    const Vec3f forward = ahead();
    const Sides sides = sidesOf(forward, m_heading);
    const Vec3f way = RR_vec3Sub(place, m_eye);
    const float depth = RR_vec3Dot(way, forward);
    if (depth <= NEAR_LIMIT) {
        return std::nullopt;
    }
    const float scale = m_area.h / 2 / halfHeight() / depth;
    return SDL_FPoint{m_area.x + m_area.w / 2 + RR_vec3Dot(way, sides.right) * scale, m_area.y + m_area.h / 2 - RR_vec3Dot(way, sides.up) * scale};
}

float EditorCamera::metresEachUnit(const Vec3f& place) const {
    const float depth = std::max(RR_vec3Dot(RR_vec3Sub(place, m_eye), ahead()), NEAR_LIMIT);
    return depth * halfHeight() / (m_area.h / 2);
}
