#include "free_look.hpp"

#include <algorithm>
#include <cmath>
#include <optional>

#include "game/core/angles.hpp"
#include "game/core/numbers.hpp"

namespace {

constexpr Vec3f STRAIGHT_UP = {0, 0, 1};
constexpr float TURN_SPEED = 3.2f;   // radians a second
constexpr float RAISE_SPEED = 1.8f;
constexpr float LOWEST = -0.1f;      // the eye's angle above the bike, in radians
constexpr float HIGHEST = 1.35f;
constexpr float WAIT = 1.5f;         // seconds without the stick until it goes back
constexpr float BACK_RATE = 3;       // of the angle, a second
constexpr float QUICK_BACK_RATE = 14;
constexpr float CLEARANCE = 0.4f;       // metres of the eye above the ground
constexpr float LEAST_CLEARANCE = 0.1f;  // while it is still on the way up
constexpr float QUICKEST = 40;           // metres a second that it moves out of the way of something
constexpr float MOST_LIFT = 3;          // where the ground is higher than that above the straight way, the way ends

float raiseBy(const Vec3f& arm, float pitch) {
    const float now = std::atan2(arm.z, std::hypot(arm.x, arm.y));
    // The usual camera may be higher or lower than that by itself.
    return RR_clampF(pitch, std::min(LOWEST - now, 0.0f), std::max(HIGHEST - now, 0.0f));
}

std::optional<float> groundAt(const Ground& ground, const Vec3f& place, float search_from) {
    GroundPoint point;
    point.x = place.x * GROUND_UNITS_PER_METRE;
    point.y = place.y * GROUND_UNITS_PER_METRE;
    point.z = search_from * GROUND_UNITS_PER_METRE;
    return RR_objUpdateGround(ground, point) ? std::optional(point.z / GROUND_UNITS_PER_METRE) : std::nullopt;
}

struct Spot {
    bool is_open = true;
    float lift = 0;  // metres that the eye has to be higher there
};
// `last_height`: of the way just before it.
Spot lookAtSpot(const Ground& ground, const Vec3f& place, float last_height) {
    const std::optional<float> height = groundAt(ground, place, std::max(place.z, last_height));
    if (!height) {
        return {};
    }
    if (*height > last_height) {
        // Ground that rises has nothing below it. A tunnel's roof has, and the way would go through it.
        const std::optional<float> below = groundAt(ground, place, last_height);
        if (below && *below <= last_height) {
            return {false, 0};
        }
    }
    const float lift = std::max(*height + CLEARANCE - place.z, 0.0f);
    return {lift <= MOST_LIFT, lift};
}

struct OpenWay {
    float reach = 0;  // how much of the arm there is room for
    float lift = 0;   // at that place, if nothing is in the way
};
// From the bike outward, up to `end` of the arm: over what isn't too high, but not through anything. It ends exactly where the
// room does, and a slope gets too high at one place after the other, so nothing here jumps while the camera turns or the bike moves.
OpenWay findOpenWay(const Ground& ground, const Vec3f& from, const Vec3f& arm, float end) {
    constexpr int STEPS = 24, HALVINGS = 6;
    OpenWay way;
    float height = from.z;
    const auto try_to = [&](float reach) {
        const Vec3f place = RR_vec3Add(from, RR_vec3Scale(arm, reach));
        const Spot spot = lookAtSpot(ground, place, height);
        if (spot.is_open) {
            way = {reach, spot.lift};
            height = place.z + spot.lift;
        }
        return spot.is_open;
    };
    const float step = end / STEPS;
    for (int i = 1; i <= STEPS; i++) {
        if (!try_to(step * static_cast<float>(i))) {
            for (float part = step / 2; part > step / (1 << HALVINGS); part /= 2) {
                try_to(way.reach + part);
            }
            constexpr float GAP = 0.3f;  // metres, so that the picture doesn't cut into it
            way.reach = std::max(way.reach - GAP / std::max(RR_vec3Length(arm), 1.0f), 0.0f);
            break;
        }
    }
    return way;
}

}  // namespace

void FreeLook::turn(const StickPush& push, const CameraPlace& usual, const Ground& ground, float seconds, bool is_riding) {
    if (!push.is_on) {
        reset();
        return;
    }
    const bool is_pushed = push.turn != 0 || push.raise != 0;
    m_idle = is_pushed ? 0 : m_idle + seconds;
    if (is_pushed) {
        m_yaw = RR_angleWrap(m_yaw - push.turn * TURN_SPEED * seconds);
        m_pitch = raiseBy(RR_vec3Sub(usual.eye, usual.middle), m_pitch + push.raise * RAISE_SPEED * seconds);
        m_is_used = true;
        m_goes_back = false;
    }
    m_goes_back = m_goes_back || push.goes_back;  // a short press is enough
    const float rate = m_goes_back ? QUICK_BACK_RATE : m_idle > WAIT && is_riding ? BACK_RATE : 0;
    m_yaw *= std::exp(-rate * seconds);
    m_pitch *= std::exp(-rate * seconds);
    constexpr float NOTHING = 0.002f;
    if (rate > 0 && std::fabs(m_yaw) + std::fabs(m_pitch) < NOTHING) {
        reset();
    }
    if (m_is_used) {
        findChange(usual, ground, seconds);
    }
}

// How far out and how much higher the eye is now. A wall or a hill can be there from one picture to the next. Then it moves
// quickly, but doesn't jump: for a tenth of a second something may be in the way.
void FreeLook::makeRoom(const Ground& ground, const Vec3f& from, const Vec3f& arm, float seconds) {
    constexpr float LET_OUT = 1;                      // of the reach, a second
    constexpr float LIFT_RATE = 12, LOWER_RATE = 4;  // of what is left, a second
    const float most = QUICKEST * seconds;
    const float room = findOpenWay(ground, from, arm, 1).reach;
    m_reach = std::max(std::min(room, m_reach + LET_OUT * seconds), m_reach - most / std::max(RR_vec3Length(arm), 1.0f));

    float lift = 0;
    if (m_reach <= room) {
        lift = findOpenWay(ground, from, arm, m_reach).lift;
    } else {
        const Vec3f place = RR_vec3Add(from, RR_vec3Scale(arm, m_reach));
        if (const std::optional<float> height = groundAt(ground, place, place.z + m_lift)) {
            lift = RR_clampF(*height + CLEARANCE - place.z, 0, MOST_LIFT);
        }
    }
    const float least = std::min(lift - (CLEARANCE - LEAST_CLEARANCE), m_lift + most);
    m_lift = std::max(m_lift + (lift - m_lift) * (1 - std::exp(-(lift > m_lift ? LIFT_RATE : LOWER_RATE) * seconds)), least);
}

void FreeLook::findChange(const CameraPlace& usual, const Ground& ground, float seconds) {
    const auto turned = [&](const Vec3f& v) { return RR_vec3RotateAxis(v, STRAIGHT_UP, m_yaw); };
    Vec3f arm = turned(RR_vec3Sub(usual.eye, usual.middle));
    Vec3f ahead = turned(RR_vec3Sub(usual.target, usual.middle));
    Vec3f outward = {arm.x, arm.y, 0};
    if (RR_vec3Normalize(outward) > 0.01f) {
        const Vec3f axis = RR_vec3Cross(outward, STRAIGHT_UP);
        const float pitch = raiseBy(arm, m_pitch);
        arm = RR_vec3RotateAxis(arm, axis, pitch);
        ahead = RR_vec3RotateAxis(ahead, axis, pitch);
    }
    // Who lies half in the ground still looks from above it.
    constexpr float SEARCH_ABOVE = 1.5f;  // less than a tunnel's height
    Vec3f from = usual.middle;
    const std::optional<float> height = groundAt(ground, from, from.z + SEARCH_ABOVE);
    const float most = QUICKEST * seconds;
    m_sunk = RR_clampF(height ? std::max(*height + CLEARANCE - from.z, 0.0f) : 0, m_sunk - most, m_sunk + most);
    from.z += m_sunk;
    makeRoom(ground, from, arm, seconds);

    // With hardly any room beside the bike it looks down from above him.
    constexpr float CLOSE = 0.35f, ABOVE = 2;
    const float closeness = std::max(1 - m_reach / CLOSE, 0.0f);
    float above = closeness * ABOVE;
    if (above > 0) {
        const float top = from.z + ABOVE + CLEARANCE;
        if (const std::optional<float> roof = groundAt(ground, from, top); roof && *roof > from.z) {
            above = std::min(above, std::max(*roof - CLEARANCE - from.z, 0.0f));
        }
    }
    ahead = RR_vec3Scale(ahead, 1 - 0.6f * closeness);
    Vec3f eye = RR_vec3Add(from, RR_vec3Scale(arm, m_reach));
    eye.z += m_lift + above;

    // Near the usual place it goes over into that one.
    constexpr float FULL_FROM = 0.15f;
    const float part = std::min((std::fabs(m_yaw) + std::fabs(m_pitch)) / FULL_FROM, 1.0f);
    m_change.eye = RR_vec3Scale(RR_vec3Sub(eye, usual.eye), part);
    m_change.target = RR_vec3Scale(RR_vec3Sub(RR_vec3Add(usual.middle, ahead), usual.target), part);
    m_change.up = RR_vec3Scale(RR_vec3Sub(turned(usual.up), usual.up), part);
}

CameraPlace FreeLook::placeFor(const CameraPlace& usual) const {
    if (!m_is_used) {
        return usual;
    }
    return {RR_vec3Add(usual.eye, m_change.eye), RR_vec3Add(usual.target, m_change.target), RR_vec3Add(usual.up, m_change.up), usual.middle};
}
