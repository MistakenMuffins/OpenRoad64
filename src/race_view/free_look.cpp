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
constexpr float SPEED_UP_RATE = 7;   // of what is missing of the stick's speed, a second
constexpr float SLOW_DOWN_RATE = 12;
constexpr float NEAR_END_RATE = 8;   // of the way that is left to the highest or lowest place, a second: it comes to rest there
constexpr float BACK_RATE = 4;       // the greater, the sooner it is back
constexpr float QUICK_BACK_RATE = 16;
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

// Where the way from `from` to `to` goes through a wall for the first time: 0 to 1 of it, or more than 1 if nowhere.
constexpr float NO_WALL = 2;
float findSheet(const Vec3f& from, const Vec3f& to, const Wall& wall) {
    const Vec2f way = {to.x - from.x, to.y - from.y}, along = {wall.b.x - wall.a.x, wall.b.y - wall.a.y}, begin = {wall.a.x - from.x, wall.a.y - from.y};
    const float across = way.x * along.y - way.y * along.x;
    if (std::fabs(across) < 1e-6f) {
        return NO_WALL;  // side by side
    }
    const float part = (begin.x * along.y - begin.y * along.x) / across;
    const float place = (begin.x * way.y - begin.y * way.x) / across;  // on the wall
    if (part < 0 || part > 1 || place < 0 || place > 1) {
        return NO_WALL;
    }
    const float above = RR_vec3Lerp(from, to, part).z - RR_vec3Lerp(wall.a, wall.b, place).z;
    return above >= 0 && above <= wall.height ? part : NO_WALL;
}
float findTriangle(const Vec3f& from, const Vec3f& to, const Wall& wall) {
    const Vec3f way = RR_vec3Sub(to, from), first = RR_vec3Sub(wall.b, wall.a), second = RR_vec3Sub(wall.c, wall.a);
    const Vec3f across = RR_vec3Cross(way, second);
    const float volume = RR_vec3Dot(first, across);
    if (std::fabs(volume) < 1e-6f) {
        return NO_WALL;
    }
    const Vec3f begin = RR_vec3Sub(from, wall.a);
    const Vec3f other = RR_vec3Cross(begin, first);
    const float u = RR_vec3Dot(begin, across) / volume, v = RR_vec3Dot(way, other) / volume;
    const float part = RR_vec3Dot(second, other) / volume;
    return u >= 0 && v >= 0 && u + v <= 1 && part >= 0 && part <= 1 ? part : NO_WALL;
}
// From a to b is only its front: it goes back from there by its thickness, as in RR_sphereBoxSweepTime.
float findBox(const Vec3f& from, const Vec3f& to, const Wall& box) {
    Vec3f along = {box.a.x - box.b.x, box.a.y - box.b.y, 0};
    const float length = RR_vec3Normalize(along);
    const Vec3f front = RR_vec3Cross(STRAIGHT_UP, along);
    const Vec3f begin = RR_vec3Sub(from, box.b), way = RR_vec3Sub(to, from);
    float enters = -1, leaves = NO_WALL;
    const auto cut = [&](float place, float speed, float low, float high) {
        if (std::fabs(speed) < 1e-6f) {
            leaves = place >= low && place <= high ? leaves : -1;
            return;
        }
        const auto [first, last] = std::minmax({(low - place) / speed, (high - place) / speed});
        enters = std::max(enters, first);
        leaves = std::min(leaves, last);
    };
    cut(RR_vec3Dot(begin, along), RR_vec3Dot(way, along), 0, length);
    cut(RR_vec3Dot(begin, front), RR_vec3Dot(way, front), -box.thickness, 0);
    cut(from.z, way.z, box.a.z, box.a.z + box.height);
    // Who is inside already has no wall before him.
    return enters >= 0 && enters <= 1 && enters <= leaves ? enters : NO_WALL;
}
float findOneWall(const Vec3f& from, const Vec3f& to, const Wall& wall) {
    switch (wall.kind) {
        case WallKind::SHEET: return findSheet(from, to, wall);
        case WallKind::BOX: return findBox(from, to, wall);
        case WallKind::TRIANGLE: return findTriangle(from, to, wall);
    }
    return NO_WALL;
}
// The walls of tunnels, houses and rails are not in the ground's heights: their cells have lists of them for each square.
float findWall(const WorldMap& map, const Vec3f& from, const Vec3f& to) {
    const float square_size = static_cast<float>(map.cell_size) / GROUND_UNITS_PER_METRE / WorldCell::SQUARES;
    const int most = map.width * WorldCell::SQUARES;
    const auto square_at = [&](float place) { return static_cast<int>(std::floor(place / square_size)) + most / 2; };
    const auto [first_x, last_x] = std::minmax({square_at(from.x), square_at(to.x)});
    const auto [first_y, last_y] = std::minmax({square_at(from.y), square_at(to.y)});
    float nearest = NO_WALL;
    for (int x = std::max(first_x, 0); x <= std::min(last_x, most - 1); x++) {
        for (int y = std::max(first_y, 0); y <= std::min(last_y, most - 1); y++) {
            const WorldCell& cell = map.cell(x / WorldCell::SQUARES, y / WorldCell::SQUARES);
            if (!cell.exists) {
                continue;
            }
            const ListPart list = cell.square(x % WorldCell::SQUARES, y % WorldCell::SQUARES).walls;
            for (std::uint32_t i = 0; i < list.count; i++) {
                nearest = std::min(nearest, findOneWall(from, to, cell.walls[cell.wall_numbers[list.first + i]]));
            }
        }
    }
    return nearest;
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

// So far away from it that the picture doesn't cut into it.
float beforeWall(float reach, const Vec3f& arm) {
    constexpr float GAP = 0.3f;  // metres
    return std::max(reach - GAP / std::max(RR_vec3Length(arm), 1.0f), 0.0f);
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
            way.reach = beforeWall(way.reach, arm);
            break;
        }
    }
    return way;
}

}  // namespace

void FreeLook::Swing::follow(float wanted_speed, float seconds) {
    const bool is_faster = std::fabs(wanted_speed) > std::fabs(speed) && wanted_speed * speed >= 0;
    const float rate = is_faster ? SPEED_UP_RATE : SLOW_DOWN_RATE;
    const float left = std::exp(-rate * seconds);
    angle += wanted_speed * seconds + (speed - wanted_speed) * (1 - left) / rate;
    speed = wanted_speed + (speed - wanted_speed) * left;
}

// As a spring that is damped just so much that it doesn't swing past the middle.
void FreeLook::Swing::goHome(float rate, float seconds) {
    const float pull = (speed + rate * angle) * seconds;
    const float left = std::exp(-rate * seconds);
    angle = (angle + pull) * left;
    speed = (speed - rate * pull) * left;
}

void FreeLook::turn(const StickPush& push, const CameraPlace& usual, const Ground& ground, float seconds, bool is_riding) {
    if (!push.is_on) {
        reset();
        return;
    }
    const bool is_moved = push.turned != 0 || push.raised != 0;
    const bool is_pushed = is_moved || push.turn != 0 || push.raise != 0;
    m_idle = is_pushed ? 0 : m_idle + seconds;
    if (is_pushed) {
        m_is_used = true;
        m_goes_back = false;
        // On its way back it may be much faster, but now it is the stick's again.
        m_yaw.limitSpeed(-TURN_SPEED, TURN_SPEED);
        m_pitch.limitSpeed(-RAISE_SPEED, RAISE_SPEED);
    }
    if (is_moved) {
        // The hand on the mouse already moves softly, and wants to see it at once.
        m_yaw = {m_yaw.angle - push.turned, 0};
        m_pitch = {m_pitch.angle + push.raised, 0};
    }
    m_goes_back = m_goes_back || push.goes_back;  // a short press is enough
    const Vec3f arm = RR_vec3Sub(usual.eye, usual.middle);
    if (m_goes_back || (m_idle > WAIT && is_riding)) {
        const float rate = m_goes_back ? QUICK_BACK_RATE : BACK_RATE;
        m_yaw.goHome(rate, seconds);
        m_pitch.goHome(rate, seconds);
        constexpr float NOTHING = 0.002f;
        if (std::fabs(m_yaw.angle) + std::fabs(m_pitch.angle) < NOTHING && std::fabs(m_yaw.speed) + std::fabs(m_pitch.speed) < NOTHING * rate) {
            reset();
        }
    } else {
        m_yaw.follow(-push.turn * TURN_SPEED, seconds);
        // The less room there is, the more slowly it goes up or down, and may be wanted to.
        const float quickest_down = std::min((raiseBy(arm, -PI) - m_pitch.angle) * NEAR_END_RATE, 0.0f);
        const float quickest_up = std::max((raiseBy(arm, PI) - m_pitch.angle) * NEAR_END_RATE, 0.0f);
        m_pitch.limitSpeed(quickest_down, quickest_up);
        m_pitch.follow(RR_clampF(push.raise * RAISE_SPEED, quickest_down, quickest_up), seconds);
    }
    m_yaw.angle = RR_angleWrap(m_yaw.angle);
    m_pitch.angle = raiseBy(arm, m_pitch.angle);
    if (m_is_used) {
        findChange(usual, ground, seconds);
    }
}

// How far out and how much higher the eye is now. A wall or a hill can be there from one picture to the next. Then it moves
// quickly, but doesn't jump: for a moment something may be in the way.
void FreeLook::makeRoom(const Ground& ground, const Vec3f& from, const Vec3f& arm, float seconds) {
    constexpr float LET_OUT = 1;                      // of the reach, a second
    constexpr float LIFT_RATE = 12, LOWER_RATE = 4;  // of what is left, a second
    const float most = QUICKEST * seconds;
    // Not with m_lift: that follows from the room, and the two would go up and down in turns.
    const OpenWay open = findOpenWay(ground, from, arm, 1);
    const float wall = findWall(ground.map, from, RR_vec3Add(RR_vec3Add(from, RR_vec3Scale(arm, open.reach)), {0, 0, open.lift}));
    const float room = wall <= 1 ? beforeWall(wall * open.reach, arm) : open.reach;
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
    const auto turned = [&](const Vec3f& v) { return RR_vec3RotateAxis(v, STRAIGHT_UP, m_yaw.angle); };
    Vec3f arm = turned(RR_vec3Sub(usual.eye, usual.middle));
    Vec3f ahead = turned(RR_vec3Sub(usual.target, usual.middle));
    Vec3f outward = {arm.x, arm.y, 0};
    if (RR_vec3Normalize(outward) > 0.01f) {
        const Vec3f axis = RR_vec3Cross(outward, STRAIGHT_UP);
        const float pitch = raiseBy(arm, m_pitch.angle);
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
    const CameraPlace turned_place = {RR_vec3Add(usual.middle, arm), RR_vec3Add(usual.middle, ahead), turned(usual.up), usual.middle};

    // With hardly any room beside the bike it looks down from above him.
    constexpr float CLOSE = 0.35f, ABOVE = 2;
    const float closeness = std::max(1 - m_reach / CLOSE, 0.0f);
    float above = closeness * ABOVE;
    if (above > 0) {
        const float top = from.z + ABOVE + CLEARANCE;
        const float floor = std::max(from.z, height.value_or(from.z) + CLEARANCE);
        if (const std::optional<float> roof = groundAt(ground, from, top); roof && *roof > floor) {
            above = std::min(above, std::max(*roof - CLEARANCE - from.z, 0.0f));
        }
    }
    m_above = RR_clampF(above, m_above - most, m_above + most);
    ahead = RR_vec3Scale(ahead, 1 - 0.6f * closeness);
    Vec3f eye = RR_vec3Add(from, RR_vec3Scale(arm, m_reach));
    eye.z += m_lift + m_above;

    // Only turned it would be right at the usual place to begin with. What is in its way counts little by little, as the usual
    // camera doesn't care about that.
    constexpr float FULL_FROM = 0.15f;
    const float near = std::min((std::fabs(m_yaw.angle) + std::fabs(m_pitch.angle)) / FULL_FROM, 1.0f);
    const float part = near * near * (3 - 2 * near);
    m_change.eye = RR_vec3Sub(RR_vec3Lerp(turned_place.eye, eye, part), usual.eye);
    m_change.target = RR_vec3Sub(RR_vec3Lerp(turned_place.target, RR_vec3Add(usual.middle, ahead), part), usual.target);
    m_change.up = RR_vec3Sub(turned_place.up, usual.up);
}

CameraPlace FreeLook::placeFor(const CameraPlace& usual) const {
    if (!m_is_used) {
        return usual;
    }
    return {RR_vec3Add(usual.eye, m_change.eye), RR_vec3Add(usual.target, m_change.target), RR_vec3Add(usual.up, m_change.up), usual.middle};
}
