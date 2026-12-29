#include "game/cars/car_stuck.hpp"

#include <algorithm>
#include <cmath>

#include "game/cars/car_others.hpp"
#include "game/cars/car_route.hpp"
#include "game/cars/car_steering.hpp"
#include "game/core/angles.hpp"
#include "game/core/numbers.hpp"

namespace {

constexpr int MOST_TRIES = 4;
constexpr int MOST_TRIES_SEEN = 8;  // when a player looks on

bool isSeen(const CarSelf& self, const Vec2f& place) {
    constexpr float NEAR = 120;  // metres
    for (const auto [id, rider] : self.ride.world.riders) {
        if (isSomebodys(rider) && RR_vec2DistanceSq(RR_vec3ToVec2(rider.body.body.pos), place) < NEAR * NEAR) {
            return true;
        }
    }
    return false;
}

// It stands there, as if it had stopped.
void standAt(Vehicle& car, const Vec3f& pos, const Vec2f& along) {
    Body& body = car.body;
    body.pos = body.pos_next = pos;
    body.vel = body.vel_next = {};
    body.speed = body.speed_next = 0;
    body.ang_vel = body.ang_vel_next = body.ang_mom = {};
    body.euler = body.euler_next = {0, 0, RR_angleWrap(RR_atan2Fast(along.y, along.x))};
    body.quat = body.quat_next = RR_eulerToQuat(body.euler);
    body.axes = body.axes_next = RR_quatToAxes(body.quat);
    RR_bodyClearForces(body);
    RR_bodyClearImpulses(body);
    car.level_side = {-along.y, along.x, 0};
    car.off_world = false;
    RR_objInit(car.obj[0]);
    RR_objInit(car.obj[1]);
    car.state.motion = {};
}

// Into its lane at the first free place ahead, if there is one.
bool standAhead(CarSelf& self, float height) {
    constexpr float LEAST = 10, FARTHEST = 200;  // metres
    constexpr float FREE_METRES = 8, FREE_SECONDS = 1.5f;
    constexpr float ABOVE = 1.5f;
    const CarRoad road(self, FARTHEST);
    for (const CarSpot& spot : road.spots()) {
        const Vec2f place = spot.at(spot.lane);
        // Along the ground from place to place, so that it stays on a bridge or in a tunnel.
        GroundPoint point;
        point.x = place.x * GROUND_UNITS_PER_METRE;
        point.y = place.y * GROUND_UNITS_PER_METRE;
        point.z = (height + ABOVE) * GROUND_UNITS_PER_METRE;
        if (!RR_objUpdateGround(self.ride.ground, point)) {
            continue;
        }
        height = point.z / GROUND_UNITS_PER_METRE;
        // Where it stands now it got stuck.
        if (spot.dist < LEAST || spot.is_junction || isAnybodyNear(self, place, height, FREE_METRES + self.car.length * 0.5f, FREE_SECONDS, true)) {
            continue;
        }
        standAt(self.car, {place.x, place.y, height}, spot.along);
        return true;
    }
    return false;
}

// Puts it into its lane, from where it was last on a road. Near the end of a road there may only be room the other way. False if there
// is no such place now.
bool putBack(CarSelf& self) {
    CarWay& way = self.way;
    float height = self.car.body.pos_next.z;
    if (way.road_curve != NO_CURVE) {
        way.curve = way.road_curve;
        way.t = way.road_t;
        height = way.road_height;
    }
    if (way.curve == NO_CURVE) {
        return false;
    }
    for (int i = 0; i < 2; i++) {
        way.next_ends = {NO_END, NO_END, NO_END};
        chooseAnyWay(self);
        if (standAhead(self, height)) {
            CarWay fresh;
            fresh.is_done = way.is_done;
            fresh.next_task = way.next_task;
            fresh.next_aim = way.next_aim;
            fresh.next_distance = way.next_distance;
            way = fresh;
            return true;
        }
        way.is_against = !way.is_against;
    }
    return false;
}

// One more try didn't help. After so many it is put back; a car that players can see tries it more often.
bool isPutBackAfterTry(CarSelf& self) {
    self.way.tries++;
    return self.way.tries > MOST_TRIES && (self.way.tries > MOST_TRIES_SEEN || !isSeen(self, self.pos())) && putBack(self);
}

}  // namespace

void noticeStuck(CarSelf& self, const CarControls& controls, bool is_blocked, bool is_by_fixed, int free_side) {
    constexpr float SLOW = 0.6f, GOOD_SPEED = 4;  // metres a second
    constexpr float STUCK_SECONDS = 1.5f;
    constexpr float WAIT_SECONDS = 6;
    constexpr float FREE_SECONDS = 5;
    CarWay& way = self.way;
    const float seconds = self.seconds();
    const float speed = std::fabs(self.speed());
    way.move_time += seconds;
    if (speed > GOOD_SPEED) {
        way.stuck_time = way.wait_time = 0;
        way.free_time += seconds;
        way.tries = way.free_time > FREE_SECONDS ? 0 : way.tries;
    } else {
        way.free_time = 0;
    }
    if (way.move != CarMove::NONE && way.move != CarMove::RUNS_UP) {
        return;  // these look after themselves
    }
    if (speed < SLOW / slowness(self)) {
        way.stuck_time += controls.throttle > 0.2f ? seconds : 0;
        way.wait_time += is_by_fixed ? seconds * 3 : is_blocked ? seconds : 0;
    }
    if (way.stuck_time > STUCK_SECONDS || way.wait_time > WAIT_SECONDS) {
        way.stuck_time = way.wait_time = 0;
        way.goes_straight = false;
        if (isPutBackAfterTry(self)) {
            return;
        }
        beginMove(way, CarMove::BACKS_OFF);
        // Where it looks free, and when that didn't help once to the one side and once to the other.
        const bool goes_there = free_side != 0 && way.tries <= 2;
        way.move_side = static_cast<std::int8_t>(goes_there ? free_side : way.tries % 2 != 0 ? 1 : -1);
    }
}

void giveUpTurn(CarSelf& self) {
    self.way.tries = std::max(self.way.tries, MOST_TRIES);
    isPutBackAfterTry(self);
}

CarControls backOff(CarSelf& self) {
    constexpr float SPEED = 3.5f;
    constexpr float NO_FURTHER = 0.8f;  // seconds without getting anywhere
    CarWay& way = self.way;
    const float longest = (2.2f + 0.6f * static_cast<float>(way.tries)) * slowness(self);
    way.stuck_time = std::fabs(self.speed()) < 0.3f / slowness(self) ? way.stuck_time + self.seconds() : 0;
    const bool is_stuck = way.stuck_time > NO_FURTHER;
    if (way.move_time > longest || is_stuck || !hasRoom(self, true, 1)) {
        beginMove(way, CarMove::NONE);
        way.stuck_time = 0;
        if (is_stuck) {
            isPutBackAfterTry(self);  // it gets on neither forwards nor backwards
        }
        return standStill(self);
    }
    CarControls controls;
    // The front swings to that side.
    steerCurve(self, static_cast<float>(way.move_side) * 0.6f / turnRadius(self.car, self.tuning, 0), controls);
    setSpeedBack(self, SPEED, controls);
    return controls;
}
