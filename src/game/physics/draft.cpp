#include "game/physics/draft.hpp"

namespace {

constexpr float MIN_SPEED = 15;       // of both, for all of this
constexpr float MAX_DISTANCE = 25;    // of the slipstream, as in RR_collideBikeBike
constexpr float LESS_DRAG = 0.1f;     // right behind the other
constexpr float COS_45_DEGREES = 0.707f;
constexpr float RACERS_PUSH = 480;    // divided by the distance
constexpr float PLAYERS_PUSH = 800;
constexpr float NEAREST = 4;          // the push doesn't get stronger below this distance

bool areRiding(const Bike& a, const Bike& b) {
    return !a.tumbling && !b.tumbling && !(a.body.speed < MIN_SPEED) && !(b.body.speed < MIN_SPEED);
}

void pushApart(Rider& a, Rider& b, const Vec3f& way, float distance, float strength) {
    if (!areRiding(a.machine, b.machine)) {
        return;
    }
    if (distance < NEAREST) {
        distance = NEAREST;
    }
    const Vec3f push = RR_vec3Scale(way, strength / distance);
    if (a.order > b.order) {
        a.machine.body.force = RR_vec3Add(a.machine.body.force, push);
    } else {
        b.machine.body.force = RR_vec3Sub(b.machine.body.force, push);
    }
}

}  // namespace

// The one who rides away from the other, within 45 degrees, gets it. So it is the one in front.
void RR_racersDraft(Rider& a, Rider& b, const Vec3f& way, float distance) {
    Bike& bike_a = a.machine;
    Bike& bike_b = b.machine;
    if (!areRiding(bike_a, bike_b)) {
        return;
    }
    const float closeness = 1 - distance / MAX_DISTANCE;
    if (RR_vec3Dot(bike_a.body.vel, way) / bike_a.body.speed > COS_45_DEGREES) {
        bike_a.drag_factor = 1 - closeness * LESS_DRAG;
    }
    if (-RR_vec3Dot(bike_b.body.vel, way) / bike_b.body.speed > COS_45_DEGREES) {
        bike_b.drag_factor = 1 - closeness * LESS_DRAG;
    }
}

void RR_racersRepel(Rider& a, Rider& b, const Vec3f& way, float distance) { pushApart(a, b, way, distance, RACERS_PUSH); }

void RR_playersRepel(Rider& a, Rider& b, const Vec3f& way, float distance) { pushApart(a, b, way, distance, PLAYERS_PUSH); }
