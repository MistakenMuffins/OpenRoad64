#include "game/physics/collide.hpp"

#include <algorithm>
#include <cmath>
#include <optional>
#include <span>

#include "game/cars/car_body.hpp"
#include "game/core/quadratic.hpp"
#include "game/physics/wheel_forces.hpp"

namespace {

constexpr float MISS_HEIGHT = -77;  // passes above or below

constexpr float HIT_MIN_IMPULSE = 0.55f;  // times the mass: the weakest push of a touch
constexpr float HIT_DEPTH_IMPULSE = 4;    // times the mass and the overlap: added to the push
constexpr float WALL_STOP_FACTOR = 1.02f;
constexpr float POST_EXTRA_STOP = 0.02f;  // added to the hardness

// A hop: a bike that is in the air or on its rear wheel is thrown over what it hits.
constexpr float HOP_UP = 11.43f;          // how steep: the z that the level normal gets
constexpr float HOP_SPEED_FACTOR = 0.125f;  // of the speed against the thing hit
constexpr float HOP_MIN_SPEED = 2;
constexpr float HOP_REACH = 1.6f;        // how far the top may be above the bike's middle
constexpr float HOP_MAX_FACING = -0.5f;  // the bike must ride at the wall: forward_axis dot normal
constexpr float HOP_VEHICLE_HEIGHT = 2.05f;  // a lower vehicle can always be hopped over

// The wheels see the walls this much lower.
constexpr float WHEEL_BELOW_SHEET = 0.25f;
constexpr float WHEEL_BELOW_BOX = 0.15f;

constexpr Vec3f UP = {0, 0, 1};

constexpr bool isTouch(float time) { return 0 <= time && time < 1; }

constexpr bool isWheel(int sphere) {
    return sphere == static_cast<int>(BikeSphere::FRONT_WHEEL) || sphere == static_cast<int>(BikeSphere::REAR_WHEEL);
}
constexpr bool isMiddle(int sphere) { return sphere == static_cast<int>(BikeSphere::BODY); }

void needSpheres(Body& body) {
    if (!body.spheres_ready) {
        RR_bodySpheresUpdate(body);
    }
}

// As RR_vec3Lerp, but rounds differently.
Vec3f placeAt(const Vec3f& from, const Vec3f& to, float time) {
    return {from.x + time * (to.x - from.x), from.y + time * (to.y - from.y), from.z + time * (to.z - from.z)};
}

// Of two solutions the earlier one. It may be below 0 or over 1.
float firstRoot(float a, float b, float c) {
    float t0 = 0;
    float t1 = 0;
    const int root_count = RR_solveQuadratic(a, b, c, t0, t1);
    if (root_count == 0) {
        return SWEEP_MISS;
    }
    return root_count == 2 && t1 < t0 ? t1 : t0;
}

// The touch of sphere i of a with sphere j of b, if there is one.
std::optional<Hit> findSphereHit(const Body& a, const Body& b, int i, int j) {
    const float radius_a = a.params.spheres[i].radius;
    const float radius_b = b.params.spheres[j].radius;
    const float distance_sq = RR_vec3DistanceSq(a.spheres_now[i], b.spheres_now[j]);
    Hit hit;
    if (!(distance_sq < (radius_a + radius_b) * (radius_a + radius_b))) {
        hit.time = RR_sphereSweepTime(a.spheres_now[i], a.spheres_next[i], radius_a, b.spheres_now[j], b.spheres_next[j], radius_b);
        if (!isTouch(hit.time)) {
            return std::nullopt;
        }
    }
    const Vec3f middle_a = RR_vec3Lerp(a.spheres_now[i], a.spheres_next[i], hit.time);
    const Vec3f middle_b = RR_vec3Lerp(b.spheres_now[j], b.spheres_next[j], hit.time);
    hit.sphere = i;
    hit.other_sphere = j;
    hit.place = RR_vec3Lerp(middle_a, middle_b, radius_a / (radius_a + radius_b));
    hit.normal = RR_vec3Sub(middle_a, middle_b);
    RR_vec3Normalize(hit.normal);
    if (hit.time == 0) {
        hit.depth = radius_a + radius_b - std::sqrt(distance_sq);
    }
    return hit;
}

// Whether the body passes too far from the post to touch it.
bool isFarFromPost(const Body& body, const Post& post) {
    const float distance = RR_vec2Distance(RR_vec3ToVec2(body.pos), RR_vec3ToVec2(post.place));
    return post.radius + body.params.max_radius + RR_vec2Length(RR_vec3ToVec2(body.step)) < distance;
}

// The sphere's middle has to be between foot and top. The normal is level.
std::optional<Hit> findPostHit(const Body& body, int i, const Post& post) {
    const Vec3f& now = body.spheres_now[i];
    const Vec3f& next = body.spheres_next[i];
    const float radius = body.params.spheres[i].radius;
    const auto is_beside = [&](float z) { return post.place.z <= z && z <= post.place.z + post.height; };
    const float distance = RR_vec2Distance(RR_vec3ToVec2(now), RR_vec3ToVec2(post.place));
    Hit hit;
    Vec3f middle;
    if (is_beside(now.z) && distance < radius + post.radius) {
        hit.depth = radius + post.radius - distance;
        middle = now;
    } else {
        hit.time = RR_circlePointSweepTime(RR_vec3ToVec2(now), RR_vec3ToVec2(next), radius, RR_vec3ToVec2(post.place), post.radius);
        middle = placeAt(now, next, hit.time);
        if (!is_beside(middle.z)) {
            hit.time = MISS_HEIGHT;
        }
    }
    if (!isTouch(hit.time)) {
        return std::nullopt;
    }
    hit.sphere = i;
    hit.normal = {middle.x - post.place.x, middle.y - post.place.y, 0};
    RR_vec3Normalize(hit.normal);
    hit.place = {post.place.x + hit.normal.x * post.radius, post.place.y + hit.normal.y * post.radius, middle.z};
    return hit;
}

// An upright wall without thickness, seen from a body.
struct SheetView {
    const Wall& wall;
    Vec3f normal;
    float body_side = 1;  // 1 or -1: where the body's middle is along the normal
    bool is_far = false;  // the body is too far away and stays so
    Vec3f along;          // from a to b, level and 1 long
    float inverse_length = 0;
    float rise = 0;  // how much higher b is than a

    SheetView(const Wall& sheet, const Body& body) : wall(sheet) {
        along = RR_vec3Sub(wall.b, wall.a);
        normal = RR_vec3Cross(UP, along);
        RR_vec3Normalize(normal);
        const float distance = RR_vec3Dot(RR_vec3Sub(body.pos, wall.a), normal);
        body_side = distance < 0 ? -1.0f : 1.0f;
        const float reach = body.params.max_radius;
        is_far = reach < distance * body_side && reach < (distance + RR_vec3Dot(body.step, normal)) * body_side;
        if (is_far) {
            return;
        }
        rise = along.z;
        along.z = 0;
        inverse_length = 1 / RR_vec3Normalize(along);
    }
};

struct SheetHit {
    Hit hit;
    float bottom = 0;  // the wall's height there
};

// After the wall's plane the place along the wall and the height are checked, both with the radius as
// margin. The push is always level and to the side that the body's middle is on, so a sphere that is
// through already comes back.
std::optional<SheetHit> findSheetHit(const SheetView& view, const Vec3f& now, const Vec3f& next, float radius, float height) {
    const Sweep sweep = RR_sphereWallSweepTime(now, next, radius, view.wall);
    if (!isTouch(sweep.time)) {
        return std::nullopt;
    }
    const Vec3f middle = placeAt(now, next, sweep.time);
    const Vec3f from_a = RR_vec3Sub(middle, view.wall.a);
    const float place_along = RR_vec3Dot(from_a, view.along) * view.inverse_length;  // 0 at a, 1 at b
    const float margin = radius * view.inverse_length;
    if (!(0 - margin <= place_along && place_along <= margin + 1)) {
        return std::nullopt;
    }
    SheetHit found;
    found.bottom = view.wall.a.z + view.rise * place_along;
    if (!(found.bottom - radius <= middle.z && middle.z <= found.bottom + height + radius)) {
        return std::nullopt;
    }
    Hit& hit = found.hit;
    hit.time = sweep.time;
    hit.depth = sweep.time == 0 ? sweep.depth : 0;
    float distance = RR_vec3Dot(from_a, view.normal);
    const float side = distance < 0 ? -1.0f : 1.0f;
    hit.normal = view.body_side > 0 ? view.normal : Vec3f{-view.normal.x, -view.normal.y, 0};
    if (view.body_side != side) {
        distance = 0;
    }
    // The point of the wall next to the sphere's middle.
    hit.place = {middle.x - hit.normal.x * distance * side, middle.y - hit.normal.y * distance * side, middle.z};
    return found;
}

// What a sweep against a box found, if the sphere is between its bottom and its top then.
std::optional<Hit> findBoxHit(const Body& body, int i, const Wall& box, float height, const BoxSweep& sweep) {
    const float radius = body.params.spheres[i].radius;
    if (!isTouch(sweep.time)) {
        return std::nullopt;
    }
    const Vec3f middle = placeAt(body.spheres_now[i], body.spheres_next[i], sweep.time);
    if (!(box.a.z - radius <= middle.z && middle.z <= box.a.z + height + radius)) {
        return std::nullopt;
    }
    Hit hit;
    hit.sphere = i;
    hit.time = sweep.time;
    hit.depth = sweep.time == 0 ? sweep.depth : 0;
    hit.normal = sweep.normal;
    hit.place = {middle.x - sweep.normal.x * radius, middle.y - sweep.normal.y * radius, middle.z};
    return hit;
}

BoxSweep sweepSphere(const Ride& ride, const Body& body, int i, const Wall& box) {
    return RR_sphereBoxSweepTime(ride, body.spheres_now[i], body.spheres_next[i], body.params.spheres[i].radius, box);
}

// The whole body as one sphere, for a quick test.
float sweepWholeBody(const Ride& ride, const Body& body, const Wall& box) {
    return RR_sphereBoxSweepTime(ride, body.pos, body.pos_next, body.params.max_radius, box).time;
}

// How hard a bike is thrown over something that can't move, by its speed against it.
float hopImpulse(const Bike& bike, const Vec3f& normal) {
    float speed = -RR_vec3Dot(bike.body.vel, normal);
    if (speed < 0) {
        speed = 0;
    }
    return (HOP_MIN_SPEED + HOP_SPEED_FACTOR * speed) * bike.body.params.mass;
}

Vec3f steepUp(Vec3f normal) {
    normal.z = HOP_UP;
    RR_vec3Normalize(normal);
    return normal;
}

// A bike bounces off something that can't move.
// ORIGINAL BUG left out, as nobody can notice it: the original also adds up in Bike.hit_impulse what the
// bike's middle was pushed with, against another bike with the wrong sign, and nothing reads it.
void pushOff(Bike& bike, const Hit& hit, float stop_factor, Touch& touch) {
    if (isMiddle(hit.sphere)) {
        touch.is_scraping = true;
        touch.scrape_place = hit.place;
        touch.scrape_normal = hit.normal;
    }
    touch.add(RR_bodyImpulse(bike.body, hit, stop_factor), hit);
}

// A bike touches a box: over the top, if that is low enough and it rides at that side or is above the top
// already, or off the side.
void hopOverOrPushOff(Bike& bike, const Wall& box, float height, const Hit& hit, Touch& touch) {
    Body& body = bike.body;
    const float top = box.a.z + height;
    const bool goes_over = RR_vec3Dot(hit.normal, bike.forward_axis) <= HOP_MAX_FACING || top < body.pos.z || bike.hop_step != 0;
    if (!(goes_over && top < body.pos.z + HOP_REACH && RR_bikeCanHopOver(bike))) {
        pushOff(bike, hit, WALL_STOP_FACTOR, touch);
        return;
    }
    if (bike.hop_step != 0) {
        return;
    }
    // The speed that it has upwards already is taken off.
    const Vec3f direction = steepUp(hit.normal);
    Vec3f push = RR_vec3Scale(direction, hopImpulse(bike, hit.normal));
    push.z -= body.params.mass * body.vel.z;
    const float impulse = push.z < 0 ? 0 : RR_vec3Length(push);
    body.impulse = RR_vec3AddMaxLength(body.impulse, RR_vec3Scale(direction, impulse));
    bike.hop_step = 1;
    touch.is_hop = true;
    touch.add(impulse, hit);
}

void standOn(Bike& bike, BikePoint point, float top) {
    bike.on_top[point] = true;
    bike.top[point] = top;
}

// The points of a bike that go with a sphere.
std::span<const BikePoint> pointsOf(int sphere) {
    static constexpr BikePoint BODY[] = {BikePoint::BODY};
    static constexpr BikePoint FRONT[] = {BikePoint::FRONT_WHEEL, BikePoint::FRONT_END};
    static constexpr BikePoint REAR[] = {BikePoint::REAR_WHEEL, BikePoint::REAR_END};
    switch (static_cast<BikeSphere>(sphere)) {
        case BikeSphere::BODY: return BODY;
        case BikeSphere::FRONT_WHEEL: return FRONT;
        case BikeSphere::REAR_WHEEL: return REAR;
        default: return {};
    }
}

// Seen from the vehicle as long as this lives: its movement is taken off the body's, so its box stands still.
class FromVehicle {
public:
    FromVehicle(Body& body, const Vehicle& vehicle) : m_body(body), m_vehicle(vehicle.body) {
        body.step = RR_vec3Sub(body.step, m_vehicle.step);
        body.pos_next = RR_vec3Sub(body.pos_next, m_vehicle.step);
        body.vel = RR_vec3Sub(body.vel, m_vehicle.vel);
        body.vel_next = RR_vec3Sub(body.vel_next, m_vehicle.vel);
    }
    ~FromVehicle() {
        m_body.step = RR_vec3Add(m_body.step, m_vehicle.step);
        m_body.pos_next = RR_vec3Add(m_body.pos_next, m_vehicle.step);
        m_body.vel = RR_vec3Add(m_body.vel, m_vehicle.vel);
        m_body.vel_next = RR_vec3Add(m_body.vel_next, m_vehicle.vel);
        for (int i = 0; m_has_spheres && i < m_body.params.sphere_count; i++) {
            m_body.spheres_next[i] = RR_vec3Add(m_body.spheres_next[i], m_vehicle.step);
        }
    }
    FromVehicle(const FromVehicle&) = delete;
    FromVehicle& operator=(const FromVehicle&) = delete;

    // Only once they are needed.
    void moveSpheres() {
        m_has_spheres = true;
        if (!m_body.spheres_ready) {
            RR_bodySpheresUpdate(m_body);
            return;
        }
        for (int i = 0; i < m_body.params.sphere_count; i++) {
            m_body.spheres_next[i] = RR_vec3Sub(m_body.spheres_next[i], m_vehicle.step);
        }
    }

private:
    Body& m_body;
    const Body& m_vehicle;
    bool m_has_spheres = false;
};

// a to b is the lower edge of its right side.
Wall boxOf(const Vehicle& vehicle) {
    if (vehicle.is_free) {
        return freeCarBox(vehicle, vehicle.body.pos, vehicle.body.axes);
    }
    const Body& body = vehicle.body;
    const float half_width = vehicle.width * 0.5f;
    const float half_length = vehicle.length * 0.5f;
    const Vec3f right = {body.pos.x - half_width * body.axes.y.x, body.pos.y - half_width * body.axes.y.y, body.pos.z};
    Wall box;
    box.kind = WallKind::BOX;
    box.a = {right.x - half_length * body.axes.x.x, right.y - half_length * body.axes.x.y, right.z};
    box.b = {right.x + half_length * body.axes.x.x, right.y + half_length * body.axes.x.y, right.z};
    box.height = vehicle.height;
    box.thickness = vehicle.width;
    return box;
}

// The farthest that a bike reaches towards something in the direction `way`: its radius sideways,
// max_radius along its length, and a tenth or two of the radius extra.
float bikeReach(const Body& body, const Vec3f& way) {
    return body.params.radius * 1.1f + std::fabs(RR_vec3Dot(body.axes.x, way)) * (body.params.max_radius - body.params.radius * 0.9f);
}

float relativeStep(const Body& a, const Body& b) { return RR_vec3Length(RR_vec3Sub(a.step, b.step)); }

}  // namespace

void Touch::add(float new_impulse, const Hit& hit) {
    if (impulse < new_impulse) {
        impulse = new_impulse;
        place = hit.place;
        normal = hit.normal;
    }
}

void RR_bodySpheresUpdate(Body& body) {
    for (int i = 0; i < body.params.sphere_count; i++) {
        const Vec3f& middle = body.params.spheres[i].middle;
        body.spheres_now[i] = RR_vec3Add(body.pos, RR_vec3Transform(middle, body.axes.x, body.axes.y, body.axes.z));
        body.spheres_next[i] = RR_vec3Add(body.pos_next, RR_vec3Transform(middle, body.axes_next.x, body.axes_next.y, body.axes_next.z));
    }
    body.spheres_ready = true;
}

bool RR_bikeCanHopOver(const Bike& bike) {
    return bike.wheelie_timer > 0 || bike.state == BikeState::WHEELIE || bike.state == BikeState::AIRBORNE || bike.hop_step != 0;
}

// --- When they touch ---

// Seen from b, only a moves: the distance of the middles is set equal to the sum of the radii.
float RR_sphereSweepTime(const Vec3f& from_a, const Vec3f& to_a, float radius_a, const Vec3f& from_b, const Vec3f& to_b, float radius_b) {
    const Vec3f offset = RR_vec3Sub(from_a, from_b);
    const Vec3f motion = RR_vec3Sub(RR_vec3Add(to_a, from_b), RR_vec3Add(from_a, to_b));
    return firstRoot(RR_vec3LengthSq(motion), RR_vec3Dot(offset, motion) * 2,
                     RR_vec3LengthSq(offset) - (radius_a + radius_b) * (radius_a + radius_b));
}

// The same seen from above.
float RR_circleSweepTime(const Vec2f& from_a, const Vec2f& to_a, float radius_a, const Vec2f& from_b, const Vec2f& to_b, float radius_b) {
    const Vec2f offset = RR_vec2Sub(from_a, from_b);
    const Vec2f motion = RR_vec2Sub(RR_vec2Add(to_a, from_b), RR_vec2Add(from_a, to_b));
    return firstRoot(RR_vec2Dot(motion, motion), RR_vec2Dot(offset, motion) * 2,
                     RR_vec2Dot(offset, offset) + -(radius_a + radius_b) * (radius_a + radius_b));
}

float RR_circlePointSweepTime(const Vec2f& from, const Vec2f& to, float radius, const Vec2f& middle, float middle_radius) {
    const Vec2f motion = RR_vec2Sub(to, from);
    const Vec2f offset = RR_vec2Sub(from, middle);
    return firstRoot(RR_vec2Dot(motion, motion), RR_vec2Dot(offset, motion) * 2,
                     RR_vec2Dot(offset, offset) - (radius + middle_radius) * (radius + middle_radius));
}

namespace {

// When a sphere that is `distance` from a plane touches it.
Sweep sweepToPlane(const Vec3f& motion, const Vec3f& normal, float distance, float radius) {
    const float side = distance < 0 ? -1.0f : 1.0f;
    if (!(radius < distance * side)) {
        return {0, radius - distance * side};
    }
    const float normal_motion = RR_vec3Dot(motion, normal);
    return {normal_motion * side < 0 ? (radius * side - distance) / normal_motion : SWEEP_MISS, 0};
}

}  // namespace

Sweep RR_sphereWallSweepTime(const Vec3f& from, const Vec3f& to, float radius, const Wall& wall) {
    Vec3f normal = RR_vec3Cross(UP, RR_vec3Sub(wall.b, wall.a));
    RR_vec3Normalize(normal);
    return sweepToPlane(RR_vec3Sub(to, from), normal, RR_vec3Dot(RR_vec3Sub(from, wall.a), normal), radius);
}

// First the plane, then the place on it against the three edges.
Sweep RR_sphereTriSweepTime(const Ride& ride, const Vec3f& from, const Vec3f& to, float radius, const Wall& triangle) {
    const Vec3f edge_ab = RR_vec3Sub(triangle.b, triangle.a);
    const Vec3f edge_ac = RR_vec3Sub(triangle.c, triangle.a);
    const Vec3f edge_bc = RR_vec3Sub(triangle.c, triangle.b);
    Vec3f normal = RR_vec3Cross(edge_ab, edge_ac);
    RR_vec3Normalize(normal);
    Sweep sweep = sweepToPlane(RR_vec3Sub(to, from), normal, RR_vec3Dot(RR_vec3Sub(from, triangle.a), normal), radius);
    if (sweep.time > 1 || sweep.time < 0) {
        return sweep;
    }
    const Vec3f middle = RR_vec3Lerp(from, to, sweep.time);
    const Vec3f from_a = RR_vec3Sub(middle, triangle.a);
    const Vec3f from_b = RR_vec3Sub(middle, triangle.b);
    const bool is_past_ab = RR_vec3Dot(RR_vec3Cross(edge_ab, from_a), normal) < 0;
    const bool is_past_ac = RR_vec3Dot(RR_vec3Cross(from_a, edge_ac), normal) < 0;
    const bool is_past_bc = RR_vec3Dot(RR_vec3Cross(edge_bc, from_b), normal) < 0;
    if (!is_past_ab && !is_past_ac && !is_past_bc) {
        return sweep;
    }
    float outside_distance = 0;
    if (ride.has(OriginalBug::LATE_TRIANGLE_EDGES)) {
        // ORIGINAL BUG, kept: these distances are in space. At a time after 0 the middle is just a radius
        // away from the plane, so none can be less than the radius: a touch on an edge is missed until the
        // sphere is in the plane at the start of a later step. And past two edges the greater distance
        // counts, which can miss a touch near a blunt corner.
        const auto measure = [&](bool is_past, const Vec3f& p, const Vec3f& q) {
            if (is_past) {
                outside_distance = std::max(outside_distance, RR_vec3SegmentDistance(p, q, middle));
            }
        };
        measure(is_past_ab, triangle.a, triangle.b);
        measure(is_past_ac, triangle.a, triangle.c);
        measure(is_past_bc, triangle.b, triangle.c);
    } else {
        // Along the plane, to the nearest edge.
        const Vec3f on_plane = RR_vec3Sub(middle, RR_vec3Scale(normal, RR_vec3Dot(from_a, normal)));
        outside_distance = std::min({RR_vec3SegmentDistance(triangle.a, triangle.b, on_plane),
                                     RR_vec3SegmentDistance(triangle.a, triangle.c, on_plane),
                                     RR_vec3SegmentDistance(triangle.b, triangle.c, on_plane)});
    }
    if (!(outside_distance < radius)) {
        sweep.time = SWEEP_MISS_TRIANGLE;
    }
    return sweep;
}

// The middle is measured along the box's two directions, before and after the step. For each comes the time
// at which the sphere gets into the box's range, or out of it. It touches when it is in both, at the side
// whose range it got into last.
BoxSweep RR_sphereBoxSweepTime(const Ride& ride, const Vec3f& from, const Vec3f& to, float radius, const Wall& box) {
    Vec3f along = RR_vec3Sub(box.a, box.b);
    const float length = RR_vec3Normalize(along);
    const float thickness = box.thickness;
    const Vec3f front = RR_vec3Cross(UP, along);
    const Vec3f back = RR_vec3Scale(front, -1);
    const Vec3f end_b = RR_vec3Cross(UP, front);
    const Vec3f end_a = RR_vec3Cross(front, UP);
    // How far in front of the front side it is (the back is at -thickness), and how far past the end at b
    // (the one at a is at -length).
    const Vec3f from_b = RR_vec3Sub(from, box.b);
    const Vec3f to_b = RR_vec3Sub(to, box.b);
    const float face_now = RR_vec3Dot(from_b, front);
    const float face_next = RR_vec3Dot(to_b, front);
    const float end_now = -RR_vec3Dot(from_b, along);
    const float end_next = -RR_vec3Dot(to_b, along);
    const float behind = -(radius + thickness);
    const float past_a = -(length + radius);

    const BoxSweep miss = {SWEEP_MISS, 0, front};
    const auto face_time = [&](float limit) { return (limit - face_now) / (face_next - face_now); };
    const auto end_time = [&](float limit) { return (limit - end_now) / (end_next - end_now); };

    const bool is_before = radius < face_now;
    const bool is_behind = !is_before && face_now < behind;
    if (is_before || is_behind) {
        if (is_before ? radius < face_next : face_next < behind) {
            return miss;
        }
        const float time = face_time(is_before ? radius : behind);
        const BoxSweep face = {time, 0, is_before ? front : back};
        if (radius < end_now) {
            if (radius < end_next) {
                return miss;
            }
            const float reaches_end = end_time(radius);
            return reaches_end < time ? face : BoxSweep{reaches_end, 0, end_b};
        }
        if (end_now < past_a) {
            if (end_next < past_a) {
                return miss;
            }
            const float reaches_end = end_time(past_a);
            return reaches_end < time ? face : BoxSweep{reaches_end, 0, end_a};
        }
        // It starts between the ends, but may be past one before it gets to the side.
        if (radius < end_next) {
            return time < end_time(radius) ? face : miss;
        }
        if (end_next < past_a) {
            return time < end_time(past_a) ? face : miss;
        }
        return face;
    }

    // It starts in line with the thickness.
    if (radius < end_now || end_now < past_a) {
        const bool is_past_b = radius < end_now;
        const float limit = is_past_b ? radius : past_a;
        if (is_past_b ? radius < end_next : end_next < past_a) {
            return miss;
        }
        constexpr float NEVER = 99;
        const float leaves = radius < face_next ? face_time(radius) : face_next < behind ? face_time(behind) : NEVER;
        const float time = end_time(limit);
        return time < leaves ? BoxSweep{time, 0, is_past_b ? end_b : end_a} : miss;
    }

    // It touches already: which side to push it out of, and how deep it is in there.
    const bool is_past_b = end_now > 0;
    const bool is_past_a = !is_past_b && end_now < -length;
    const bool is_past_back = face_now < -thickness;
    const bool is_past_front = face_now > 0;
    const BoxSweep out_back = {0, face_now + radius + thickness, back};
    const BoxSweep out_front = {0, radius - face_now, front};
    if (is_past_b || is_past_a) {
        const BoxSweep out_end = is_past_b ? BoxSweep{0, radius - end_now, end_b} : BoxSweep{0, end_now + radius + length, end_a};
        const float past_end = is_past_b ? end_now : -(end_now + length);
        const float past_back = -(face_now + thickness);
        if (ride.has(OriginalBug::WALL_ENDS_PUSH_SIDEWAYS)) {
            // ORIGINAL BUG, kept: past a corner this takes the side that the middle is less far past, where
            // it is the deepest.
            if (is_past_back && past_back < past_end) {
                return out_back;
            }
            if (is_past_front && face_now < past_end) {
                return out_front;
            }
        } else {
            // The shortest way out.
            if (is_past_back && past_back > past_end) {
                return out_back;
            }
            if (is_past_front && face_now > past_end) {
                return out_front;
            }
        }
        return out_end;
    }
    if (is_past_back) {
        return out_back;
    }
    if (is_past_front) {
        return out_front;
    }
    return {SWEEP_INSIDE_BOX, 0, {}};
}

// --- Near enough for a closer look ---

bool RR_bodyNearBody(const Body& a, const Body& b, float distance) {
    return !(a.params.max_radius + b.params.max_radius + relativeStep(a, b) < distance);
}

bool RR_bikeNearBike(const Body& a, const Body& b, const Vec3f& way, float distance) {
    return !(bikeReach(a, way) + bikeReach(b, way) + relativeStep(a, b) < distance);
}

bool RR_bikeNearRider(const Body& bike, const Body& rider, const Vec3f& way, float distance) {
    return !(bikeReach(bike, way) + rider.params.max_radius + relativeStep(bike, rider) < distance);
}

bool RR_bikeNearProp(const Body& bike, const Body& person, const Vec3f& way, float distance) {
    Vec3f step = RR_vec3Sub(bike.step, person.step);
    step.z = 0;
    const float reach = bike.params.radius + std::fabs(RR_vec3Dot(bike.axes.x, way)) * (bike.params.max_radius - bike.params.radius);
    return !(reach + person.params.radius + RR_vec3Length(step) < distance);
}

// --- The pushes ---

// The speed at which the two places come together, turning included, times 0.9, divided by 1 / mass and
// arm^2 / inertia of both, is the impulse that takes away 0.9 of it.
float RR_bodyPairImpulse(Body& a, Body& b, const Hit& hit) {
    constexpr float STOP_FACTOR = 0.9f;
    const Vec3f arm_a = RR_vec3Sub(hit.place, placeAt(a.pos, a.pos_next, hit.time));
    const Vec3f arm_b = RR_vec3Sub(hit.place, placeAt(b.pos, b.pos_next, hit.time));
    const Vec3f turn_a = RR_vec3Cross(arm_a, hit.normal);
    const Vec3f turn_b = RR_vec3Cross(arm_b, hit.normal);
    const float inertia_a = RR_bodyInertiaAbout(a, turn_a, true);
    const float inertia_b = RR_bodyInertiaAbout(b, turn_b, true);
    float impulse = RR_vec3Dot(b.vel_next, hit.normal) + RR_vec3Dot(b.ang_vel_next, turn_b) - RR_vec3Dot(a.vel_next, hit.normal) -
                    RR_vec3Dot(a.ang_vel_next, turn_a);
    impulse *= STOP_FACTOR;
    impulse /= 1 / a.params.mass + 1 / b.params.mass + RR_vec3Dot(turn_a, turn_a) / inertia_a + RR_vec3Dot(turn_b, turn_b) / inertia_b;
    const float min_impulse = HIT_MIN_IMPULSE * 0.5f * (a.params.mass + b.params.mass);
    if (impulse < min_impulse) {
        impulse = min_impulse;
    }
    impulse += HIT_DEPTH_IMPULSE * 0.5f * (a.params.mass + b.params.mass) * hit.depth;
    a.impulse = RR_vec3AddMaxLength(a.impulse, RR_vec3Scale(hit.normal, impulse));
    b.impulse = RR_vec3AddMaxLength(b.impulse, RR_vec3Scale(hit.normal, -impulse));
    a.ang_impulse = RR_vec3AddMaxLength(a.ang_impulse, RR_vec3Scale(turn_a, impulse));
    b.ang_impulse = RR_vec3AddMaxLength(b.ang_impulse, RR_vec3Scale(turn_b, -impulse));
    return impulse;
}

float RR_bodyImpulse(Body& body, const Hit& hit, float stop_factor) {
    const Vec3f arm = RR_vec3Sub(hit.place, RR_vec3Lerp(body.pos, body.pos_next, hit.time));
    const Vec3f turn = RR_vec3Cross(arm, hit.normal);
    const float inertia = RR_bodyInertiaAbout(body, turn, true);
    float impulse = (-RR_vec3Dot(body.vel_next, hit.normal) - RR_vec3Dot(body.ang_vel_next, turn)) * stop_factor;
    impulse = impulse / (1 / body.params.mass + RR_vec3Dot(turn, turn) / inertia);
    const float min_impulse = HIT_MIN_IMPULSE * body.params.mass;
    if (impulse < min_impulse) {
        impulse = min_impulse;
    }
    impulse += HIT_DEPTH_IMPULSE * body.params.mass * hit.depth;
    body.impulse = RR_vec3AddMaxLength(body.impulse, RR_vec3Scale(hit.normal, impulse));
    body.ang_impulse = RR_vec3AddMaxLength(body.ang_impulse, RR_vec3Scale(turn, impulse));
    return impulse;
}

// The depth stays 0, even if they overlap.
bool RR_bodyFindHit(Body& a, Body& b, Hit& hit) {
    needSpheres(a);
    needSpheres(b);
    hit.depth = 0;
    float first_time = 1;
    bool is_found = false;
    for (int i = 0; i < a.params.sphere_count; i++) {
        for (int j = 0; j < b.params.sphere_count; j++) {
            const std::optional<Hit> found = findSphereHit(a, b, i, j);
            if (found && found->time < first_time) {
                is_found = true;
                first_time = found->time;
                hit = *found;
                hit.depth = 0;
            }
        }
    }
    return is_found;
}

// --- A body against something ---

// Once for each pair of spheres that touch.
Touch RR_bodyHitBody(Body& a, Body& b) {
    needSpheres(a);
    needSpheres(b);
    Touch touch;
    for (int i = 0; i < a.params.sphere_count; i++) {
        for (int j = 0; j < b.params.sphere_count; j++) {
            if (const std::optional<Hit> hit = findSphereHit(a, b, i, j)) {
                touch.add(RR_bodyPairImpulse(a, b, *hit), *hit);
            }
        }
    }
    return touch;
}

Touch RR_bodyHitPost(Body& body, const Post& post) {
    Touch touch;
    if (isFarFromPost(body, post)) {
        return touch;
    }
    needSpheres(body);
    for (int i = 0; i < body.params.sphere_count; i++) {
        if (const std::optional<Hit> hit = findPostHit(body, i, post)) {
            touch.add(RR_bodyImpulse(body, *hit, post.hardness + POST_EXTRA_STOP), *hit);
        }
    }
    return touch;
}

Touch RR_bodyHitWall(Body& body, const Wall& sheet) {
    Touch touch;
    const SheetView view(sheet, body);
    if (view.is_far) {
        return touch;
    }
    needSpheres(body);
    for (int i = 0; i < body.params.sphere_count; i++) {
        const float radius = body.params.spheres[i].radius;
        if (std::optional<SheetHit> found = findSheetHit(view, body.spheres_now[i], body.spheres_next[i], radius, sheet.height)) {
            found->hit.sphere = i;
            touch.add(RR_bodyImpulse(body, found->hit, WALL_STOP_FACTOR), found->hit);
        }
    }
    return touch;
}

// The push goes along the triangle's normal, to the side that the body's middle is on.
Touch RR_bodyHitTri(const Ride& ride, Body& body, const Wall& triangle) {
    Touch touch;
    Vec3f normal = RR_vec3Cross(RR_vec3Sub(triangle.c, triangle.b), RR_vec3Sub(triangle.a, triangle.b));
    RR_vec3Normalize(normal);
    const float body_distance = RR_vec3Dot(RR_vec3Sub(body.pos, triangle.b), normal);
    const float body_side = body_distance < 0 ? -1.0f : 1.0f;
    const float reach = body.params.max_radius;
    if (reach < body_distance * body_side && reach < (body_distance + RR_vec3Dot(body.step, normal)) * body_side) {
        return touch;
    }
    needSpheres(body);
    for (int i = 0; i < body.params.sphere_count; i++) {
        const Vec3f& now = body.spheres_now[i];
        const Vec3f& next = body.spheres_next[i];
        const Sweep sweep = RR_sphereTriSweepTime(ride, now, next, body.params.spheres[i].radius, triangle);
        if (!isTouch(sweep.time)) {
            continue;
        }
        const Vec3f middle = placeAt(now, next, sweep.time);
        float distance = RR_vec3Dot(RR_vec3Sub(middle, triangle.b), normal);
        const float side = distance < 0 ? -1.0f : 1.0f;
        if (body_side != side) {
            distance = 0;
        }
        Hit hit;
        hit.sphere = i;
        hit.time = sweep.time;
        hit.depth = sweep.time == 0 ? sweep.depth : 0;
        hit.normal = body_side > 0 ? normal : RR_vec3Scale(normal, -1);
        hit.place = {middle.x - hit.normal.x * distance * side, middle.y - hit.normal.y * distance * side, middle.z - hit.normal.z * distance * side};
        touch.add(RR_bodyImpulse(body, hit, WALL_STOP_FACTOR), hit);
    }
    return touch;
}

// The whole body is tried first, as one sphere: if its middle is in the box, nothing happens at all.
Touch RR_bodyHitBox(const Ride& ride, Body& body, const Wall& box) {
    Touch touch;
    const float time = sweepWholeBody(ride, body, box);
    if (time < 0 || time > 1) {
        return touch;
    }
    needSpheres(body);
    for (int i = 0; i < body.params.sphere_count; i++) {
        if (const std::optional<Hit> hit = findBoxHit(body, i, box, box.height, sweepSphere(ride, body, i, box))) {
            touch.add(RR_bodyImpulse(body, *hit, WALL_STOP_FACTOR), *hit);
        }
    }
    return touch;
}

Touch RR_bodyHitVehicle(const Ride& ride, Body& body, const Vehicle& vehicle) {
    Touch touch;
    const Wall box = boxOf(vehicle);
    FromVehicle seen(body, vehicle);
    const BoxSweep whole = RR_sphereBoxSweepTime(ride, body.pos, body.pos_next, body.params.max_radius, box);
    if (whole.time < 0 || 1 < whole.time) {
        return touch;
    }
    seen.moveSpheres();
    for (int i = 0; i < body.params.sphere_count; i++) {
        if (std::optional<Hit> hit = findBoxHit(body, i, box, box.height, sweepSphere(ride, body, i, box))) {
            // Not the sphere's own, as against other boxes: near a vehicle's corner the push may go to another side than
            // the one that was touched. Perhaps not meant, but nobody can tell.
            hit->normal = whole.normal;
            touch.add(RR_bodyImpulse(body, *hit, WALL_STOP_FACTOR), *hit);
        }
    }
    return touch;
}

// --- A bike against something ---

// The other may lie under the bike: a rider or a fallen bike. A bike whose middle is higher and that can
// hop is thrown steeply up instead, and the other one down.
Touch RR_bikeHitBody(Bike& bike, Body& other) {
    constexpr float MIN_SPEED = 0.125f;
    Body& body = bike.body;
    needSpheres(body);
    needSpheres(other);
    Touch touch;
    for (int i = 0; i < body.params.sphere_count; i++) {
        for (int j = 0; j < other.params.sphere_count && bike.hop_step == 0; j++) {
            const std::optional<Hit> hit = findSphereHit(body, other, i, j);
            if (!hit) {
                continue;
            }
            if (!(body.pos.z > other.pos.z && RR_bikeCanHopOver(bike))) {
                touch.add(RR_bodyPairImpulse(body, other, *hit), *hit);
                continue;
            }
            float impulse = RR_vec3Dot(other.vel_next, hit->normal) - RR_vec3Dot(body.vel_next, hit->normal);
            if (impulse < 0) {
                impulse = 0;
            }
            impulse += MIN_SPEED;
            impulse *= 2 * HOP_SPEED_FACTOR;
            impulse *= body.params.mass;
            const Vec3f direction = steepUp(hit->normal);
            body.impulse = RR_vec3AddMaxLength(body.impulse, RR_vec3Scale(direction, impulse));
            other.impulse = RR_vec3AddMaxLength(other.impulse, RR_vec3Scale(direction, -impulse));
            bike.hop_step = 1;
            touch.is_hop = true;
            touch.add(impulse, *hit);
        }
    }
    return touch;
}

namespace {

// As findPostHit, for somebody on their feet. `foot` is where they stand.
std::optional<Hit> findPersonHit(const Body& body, int i, const Person& person) {
    const Vec3f half = {0, 0, person.height * 0.5f};
    const Vec3f foot = RR_vec3Sub(person.body.pos, half);
    const Vec3f foot_next = RR_vec3Sub(person.body.pos_next, half);
    const float person_radius = person.body.params.radius;
    const Vec3f& now = body.spheres_now[i];
    const Vec3f& next = body.spheres_next[i];
    const float radius = body.params.spheres[i].radius;
    const auto is_beside = [&](float z, float foot_z) { return foot_z <= z && z <= foot_z + person.height; };
    const float distance = RR_vec2Distance(RR_vec3ToVec2(now), RR_vec3ToVec2(foot));
    Hit hit;
    if (is_beside(now.z, foot.z) && distance < radius + person_radius) {
        hit.depth = radius + person_radius - distance;
    } else {
        hit.time = RR_circleSweepTime(RR_vec3ToVec2(now), RR_vec3ToVec2(next), radius, RR_vec3ToVec2(foot), RR_vec3ToVec2(foot_next), person_radius);
    }
    if (!isTouch(hit.time)) {
        return std::nullopt;
    }
    const Vec3f middle = hit.depth > 0 ? now : placeAt(now, next, hit.time);
    const Vec3f foot_then = hit.depth > 0 ? foot : placeAt(foot, foot_next, hit.time);
    if (!is_beside(middle.z, foot_then.z)) {
        return std::nullopt;
    }
    hit.sphere = i;
    hit.normal = {middle.x - foot_then.x, middle.y - foot_then.y, 0};
    RR_vec3Normalize(hit.normal);
    hit.place = {foot_then.x + hit.normal.x * person_radius, foot_then.y + hit.normal.y * person_radius, middle.z};
    return hit;
}

}  // namespace

// Left as it is: a bike hops over somebody much weaker than over anything else, as its mass doesn't count for the least
// speed, and even down if it already moves away from them.
Touch RR_bikeHitProp(Bike& bike, Person& person) {
    Body& body = bike.body;
    needSpheres(body);
    Touch touch;
    for (int i = 0; i < body.params.sphere_count && bike.hop_step == 0; i++) {
        const std::optional<Hit> hit = findPersonHit(body, i, person);
        if (!hit) {
            continue;
        }
        if (!RR_bikeCanHopOver(bike)) {
            touch.add(RR_bodyPairImpulse(body, person.body, *hit), *hit);
            continue;
        }
        float impulse = RR_vec3Dot(person.body.vel_next, hit->normal) - RR_vec3Dot(body.vel_next, hit->normal);
        impulse /= 1 / body.params.mass + 1 / person.body.params.mass;
        impulse += HOP_MIN_SPEED;
        impulse *= 2 * HOP_SPEED_FACTOR;
        body.impulse = RR_vec3AddMaxLength(body.impulse, RR_vec3Scale(steepUp(hit->normal), impulse));
        person.body.impulse = RR_vec3AddMaxLength(person.body.impulse, RR_vec3Scale(hit->normal, -impulse));
        bike.hop_step = 1;
        standOn(bike, BikePoint::REAR_WHEEL, person.body.pos.z + person.height * 0.5f);
        touch.is_hop = true;
        touch.add(impulse, *hit);
    }
    return touch;
}

Touch RR_bikeHitPost(Bike& bike, const Post& post) {
    Body& body = bike.body;
    Touch touch;
    if (isFarFromPost(body, post)) {
        return touch;
    }
    needSpheres(body);
    for (int i = 0; i < body.params.sphere_count; i++) {
        const std::optional<Hit> hit = findPostHit(body, i, post);
        if (!hit) {
            continue;
        }
        if (!(post.place.z + post.height < body.pos.z + HOP_REACH && RR_bikeCanHopOver(bike))) {
            pushOff(bike, *hit, post.hardness + POST_EXTRA_STOP, touch);
            continue;
        }
        if (bike.hop_step != 0) {
            continue;
        }
        const float impulse = hopImpulse(bike, hit->normal) * ((post.hardness + 1) * 0.5f);
        body.impulse = RR_vec3AddMaxLength(body.impulse, RR_vec3Scale(steepUp(hit->normal), impulse));
        bike.hop_step = 1;
        touch.is_hop = true;
        touch.add(impulse, *hit);
    }
    return touch;
}

// Over five spheres: its middle, the wheels, and the two ends that no other test knows. If it hops, the
// wall's top counts as ground for all of the bike.
Touch RR_bikeHitWall(Bike& bike, const Wall& sheet) {
    struct Moving {
        Vec3f now;
        Vec3f next;
        float radius;
    };
    Body& body = bike.body;
    Touch touch;
    const SheetView view(sheet, body);
    if (view.is_far) {
        return touch;
    }
    const auto end_now = [&](float x, float z) {
        const Vec3f arm = {x * body.axes.x.x + z * body.axes.z.x, x * body.axes.x.y + z * body.axes.z.y, x * body.axes.x.z + z * body.axes.z.z};
        return RR_vec3Add(arm, body.pos);
    };
    const BikeWheel& front = bike.wheel[WheelPlace::FRONT];
    const BikeWheel& rear = bike.wheel[WheelPlace::REAR];
    const Moving spheres[BIKE_SPHERE_COUNT] = {
        {body.pos, body.pos_next, body.params.radius},
        {front.pos, front.pos_next, front.hit_radius},
        {rear.pos, rear.pos_next, rear.hit_radius},
        {end_now(bike.params.wheelbase * 0.5f, bike.params.nose_height), bike.front_pos, bike.params.nose_radius},
        {end_now(bike.params.wheelbase * -0.5f, bike.params.tail_height), bike.rear_pos, bike.params.tail_radius},
    };
    for (int i = 0; i < BIKE_SPHERE_COUNT; i++) {
        const float height = isWheel(i) ? sheet.height - WHEEL_BELOW_SHEET : sheet.height;
        std::optional<SheetHit> found = findSheetHit(view, spheres[i].now, spheres[i].next, spheres[i].radius, height);
        if (!found) {
            continue;
        }
        Hit& hit = found->hit;
        hit.sphere = i;
        const float top = found->bottom + height;
        const bool goes_over = RR_vec3Dot(bike.forward_axis, hit.normal) <= HOP_MAX_FACING || top < body.pos.z;
        if (!(top < body.pos.z + HOP_REACH && goes_over && RR_bikeCanHopOver(bike))) {
            pushOff(bike, hit, WALL_STOP_FACTOR, touch);
            continue;
        }
        if (bike.hop_step != 0) {
            continue;
        }
        const float impulse = hopImpulse(bike, hit.normal);
        for (const BikePoint point : {BikePoint::FRONT_WHEEL, BikePoint::REAR_WHEEL, BikePoint::BODY, BikePoint::FRONT_END, BikePoint::REAR_END}) {
            standOn(bike, point, top);
        }
        body.impulse = RR_vec3AddMaxLength(body.impulse, RR_vec3Scale(steepUp(hit.normal), impulse));
        bike.hop_step = 1;
        touch.is_hop = true;
        touch.add(impulse, hit);
    }
    return touch;
}

Touch RR_bikeHitWallBox(const Ride& ride, Bike& bike, const Wall& box) {
    Body& body = bike.body;
    Touch touch;
    const float time = sweepWholeBody(ride, body, box);
    if (time < 0 || time > 1) {
        return touch;
    }
    needSpheres(body);
    for (int i = 0; i < body.params.sphere_count; i++) {
        const float height = isWheel(i) ? box.height - WHEEL_BELOW_BOX : box.height;
        if (const std::optional<Hit> hit = findBoxHit(body, i, box, height, sweepSphere(ride, body, i, box))) {
            hopOverOrPushOff(bike, box, height, *hit, touch);
        }
    }
    return touch;
}

// Here a sphere that starts within the box counts as a touch, and that part of the bike stands on the top.
// It has no normal then: a hop goes straight up, and else nothing is pushed, although the least impulse is
// returned.
Touch RR_bikeHitBox(const Ride& ride, Bike& bike, const Wall& box) {
    Body& body = bike.body;
    Touch touch;
    const float time = sweepWholeBody(ride, body, box);
    if ((time < 0 || time > 1) && time != SWEEP_INSIDE_BOX) {
        return touch;
    }
    needSpheres(body);
    for (int i = 0; i < body.params.sphere_count; i++) {
        BoxSweep sweep = sweepSphere(ride, body, i, box);
        if (sweep.time == SWEEP_INSIDE_BOX) {
            sweep.time = 0;
            for (const BikePoint point : pointsOf(i)) {
                standOn(bike, point, box.a.z + box.height);
            }
        }
        if (const std::optional<Hit> hit = findBoxHit(body, i, box, box.height, sweep)) {
            hopOverOrPushOff(bike, box, box.height, *hit, touch);
        }
    }
    return touch;
}

namespace {

// A vehicle that is low, or whose top is near, throws a bike up that can hop or is in it already: once.
bool hopsOverVehicle(const Bike& bike, const Vehicle& vehicle, const Vec3f& normal, bool is_inside) {
    const Body& body = bike.body;
    const bool is_low = vehicle.height < HOP_VEHICLE_HEIGHT || vehicle.body.pos.z + vehicle.height < body.pos.z + HOP_REACH;
    return (RR_vec3Dot(normal, body.axes.x) <= 0 || bike.hop_step != 0) && is_low && (RR_bikeCanHopOver(bike) || is_inside);
}

}  // namespace

// As RR_bikeHitBox, but it notes the vehicle, as that moves on while the bike stands on it.
Touch RR_bikeHitVehicle(const Ride& ride, Bike& bike, VehicleId id) {
    Touch touch;
    const Vehicle& vehicle = *ride.world.vehicles.find(id);
    Body& body = bike.body;
    const Wall box = boxOf(vehicle);
    FromVehicle seen(body, vehicle);
    const float time = sweepWholeBody(ride, body, box);
    if ((time < 0 || 1 < time) && time != SWEEP_INSIDE_BOX) {
        return touch;
    }
    seen.moveSpheres();
    for (int i = 0; i < body.params.sphere_count; i++) {
        BoxSweep sweep = sweepSphere(ride, body, i, box);
        const bool is_inside = sweep.time == SWEEP_INSIDE_BOX;
        if (is_inside) {
            sweep.time = 0;
            for (const BikePoint point : pointsOf(i)) {
                bike.vehicle_under[point] = id;
            }
        }
        const std::optional<Hit> hit = findBoxHit(body, i, box, box.height, sweep);
        if (!hit) {
            continue;
        }
        if (!hopsOverVehicle(bike, vehicle, hit->normal, is_inside)) {
            pushOff(bike, *hit, WALL_STOP_FACTOR, touch);
        } else if (bike.hop_step == 0) {
            const float impulse = hopImpulse(bike, hit->normal);
            body.impulse = RR_vec3AddMaxLength(body.impulse, RR_vec3Scale(steepUp(hit->normal), impulse));
            bike.hop_step = 1;
            touch.is_hop = true;
            touch.add(impulse, *hit);
        }
    }
    return touch;
}
