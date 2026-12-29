#include "game/cars/room_ahead.hpp"

#include <cmath>

#include "game/cars/car_tuning.hpp"
#include "game/riders/way.hpp"
#include "game/things/seats.hpp"
#include "game/traffic/traffic.hpp"

namespace {

constexpr float NO_LIMIT = 1000;
constexpr float STOPS_BEFORE = 2.5f;   // metres between the car and the middle of a rider
constexpr float BESIDE = 0.8f;         // room to the side
constexpr float OTHER_LEVEL = 3;       // metres up or down, and more further away: on another road
constexpr float LEVEL_BY_DIST = 0.15f;
constexpr float COMES_FAST = -8;       // metres a second: whoever comes towards it like that looks out for themselves

// Everybody whom one could run over but for `except`: riders, their bikes if they have lost them, and people on foot. Not those who are
// out and those who lie there: they never go away.
template <typename See>
void seeRiders(const World& world, const Aim& except, const See& see) {
    for (const auto [id, rider] : world.riders) {
        if (!isOutside(rider) || rider.is_out || (except.kind == AimKind::RIDER && except.rider == id)) {
            continue;
        }
        see(rider.machine.body.pos, rider.machine.body.vel);
        if (!rider.body.on_bike) {
            see(rider.body.body.pos, rider.body.body.vel);
        }
    }
    for (const auto [id, person] : world.people) {
        if (person.isUpright() && !(except.kind == AimKind::PERSON && except.person == id)) {
            see(person.body.pos, person.body.vel);
        }
    }
}

bool isOnOtherLevel(const Vec3f& a, const Vec3f& b, float away) { return std::fabs(a.z - b.z) > OTHER_LEVEL + away * LEVEL_BY_DIST; }

// How far ahead to look at that speed.
float lookAhead(float speed, float braking) { return speed * speed / braking + 20; }

}  // namespace

// It needs a third more than the shortest way, as the original's traffic does (brakeDist in traffic.cpp).
float speedWithRoom(float room, float other, float braking) {
    constexpr float WAY = 0.65f;  // times the speed squared, by the braking
    if (!(room > 0)) {
        return other > 0 ? other * 0.9f : 0;
    }
    if (other >= 0) {
        return std::sqrt(other * other + room * braking / WAY);
    }
    // Meanwhile the other one comes nearer: WAY * v * v - other * v = braking * room.
    return (other + std::sqrt(other * other + 4 * WAY * braking * room)) / (2 * WAY);
}

bool mindsRiders(const World& world, const Vehicle& car) {
    if (car.orders.minds_riders != MindsRiders::USUAL) {
        return car.orders.minds_riders == MindsRiders::YES;
    }
    const CarTask task = car.orders.task;
    const bool is_in_hurry = car.is_free ? task == CarTask::CHASE || task == CarTask::FLEE : car.mode == DriveMode::OVERTAKE;
    return world.rules.traffic_minds_riders && !is_in_hurry;
}

float speedForRiders(const World& world, const TrackPath& path, const Vehicle& car, float braking) {
    const Body& body = car.body;
    const Vec2f own = RR_vec3ToVec2(body.pos);
    const float farthest = lookAhead(body.speed, braking);
    const RoadAhead road(path, {car.node, RR_clampF(car.t, 0, 1)}, car.dir < 0, farthest);
    const float own_side = road.here().offsetOf(own);
    const Aim chased = {.kind = AimKind::RIDER, .rider = chasedBy(world, car)};
    float most = NO_LIMIT;
    seeRiders(world, chased, [&](const Vec3f& pos, const Vec3f& vel) {
        const Vec2f place = RR_vec3ToVec2(pos);
        const float away = RR_vec2Distance(place, own);
        if (away > farthest || isOnOtherLevel(pos, body.pos, away)) {
            return;
        }
        const RoadSpot& spot = road.nearestTo(place);
        const float along = spot.dist + spot.alongOf(place);
        const float speed = RR_vec2Dot(RR_vec3ToVec2(vel), spot.along);
        if (along > 0 && speed > COMES_FAST && std::fabs(spot.offsetOf(place) - own_side) < car.width * 0.5f + BESIDE) {
            most = RR_minF(most, speedWithRoom(along - car.length * 0.5f - STOPS_BEFORE, speed, braking));
        }
    });
    return most;
}

void brakeForRiders(const World& world, const Vehicle& car, CarControls& controls) {
    constexpr float STANDS = 0.3f;  // metres a second
    const Body& body = car.body;
    const float braking = tuningOf(car).braking * 0.8f;
    const Vec2f own = RR_vec3ToVec2(body.pos_next);
    // Where it goes: with its back first if it rolls backwards, or is about to.
    Vec2f front = RR_vec3ToVec2(body.axes_next.x);
    RR_vec2Normalize(front);
    const float rolls = RR_vec2Dot(RR_vec3ToVec2(body.vel), front);
    const bool is_backward = std::fabs(rolls) > STANDS ? rolls < 0 : controls.reverses;
    if (is_backward) {
        front = {-front.x, -front.y};
    }
    // It drives on a circle: so far to the left it is after a metre squared.
    const float curve = 0.5f * car.state.motion.steer_angle / car.wheelbase * (is_backward ? -1.0f : 1.0f);
    const float speed = std::fabs(rolls);
    const float farthest = lookAhead(speed, braking);
    float most = NO_LIMIT;
    seeRiders(world, car.orders.aim, [&](const Vec3f& pos, const Vec3f& vel) {
        const Vec2f way = RR_vec2Sub(RR_vec3ToVec2(pos), own);
        const float along = RR_vec2Dot(way, front);
        const float to_left = front.x * way.y - front.y * way.x;
        const float other = RR_vec2Dot(RR_vec3ToVec2(vel), front);
        if (along > 0 && along < farthest && other > COMES_FAST && !isOnOtherLevel(pos, body.pos_next, along) &&
            std::fabs(to_left - curve * along * along) < car.width * 0.5f + BESIDE) {
            most = RR_minF(most, speedWithRoom(along - car.length * 0.5f - STOPS_BEFORE, other, braking));
        }
    });
    if (speed + STANDS > most) {
        controls.throttle = 0;
        controls.brake = RR_maxF(controls.brake, speed > most || most < STANDS ? 1.0f : 0.0f);
    }
}
