#include "game/riders/way_drive.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

#include "game/cars/beside_road.hpp"
#include "game/core/angles.hpp"
#include "game/core/numbers.hpp"
#include "game/physics/bike_parts.hpp"
#include "game/riders/cpu_drive.hpp"
#include "game/riders/pace.hpp"
#include "game/things/seats.hpp"

namespace {

Vec2f placeOnMap(const Rider& rider) { return RR_vec3ToVec2(rider.machine.body.pos); }

float gravityOn(const CpuRider& self) { return (self.rider.machine.gravity_scale * 0.95f + 0.05f) * self.ride.tuning().gravity; }

float brakePower(const CpuRider& self) {
    constexpr float SHARE = 0.6f;  // the rest is for the bends in which they brake
    return SHARE * gravityOn(self) * self.rider.machine.wheel[WheelPlace::FRONT].grip_friction * self.drive.brake_grip;
}

// --- Leaning ---

// A curve of 1 / `curvature` metres; above 0 to the left.
float leanFor(CpuRider& self, float curvature) {
    const Bike& bike = self.rider.machine;
    const float speed = bike.body.speed;
    curvature = RR_clampF(curvature, -1 / TIGHTEST_CURVE, 1 / TIGHTEST_CURVE);
    const float lean = -consoleAtan(speed * speed * curvature / gravityOn(self));
    const float safe = RR_clampF(lean, -bike.safe_angle + bike.safe_center, bike.safe_angle + bike.safe_center);
    self.cpu.wanted_lean = easeOff(self, safe);
    return self.cpu.wanted_lean;
}

// The circle on which they get to `to`, from where they are and as they ride now.
float curveTo(const Rider& rider, const Vec2f& to) {
    constexpr float SLOW = 2;  // there the bike's own direction counts
    const Body& body = rider.machine.body;
    Vec2f along = body.speed > SLOW ? RR_vec3ToVec2(body.vel) : RR_vec3ToVec2(rider.machine.forward_axis);
    RR_vec2Normalize(along);
    const Vec2f way = RR_vec2Sub(to, RR_vec3ToVec2(body.pos));
    const float dist = RR_maxF(RR_vec2Length(way), 0.5f);
    const float to_left = (along.x * way.y - along.y * way.x) / dist;
    if (RR_vec2Dot(along, way) < 0) {
        return static_cast<float>(RR_signI(to_left)) / TIGHTEST_CURVE;  // behind them
    }
    return 2 * to_left / dist;
}

// --- Throttle and brake ---

void setSpeed(CpuRider& self, float wanted, RideControls& controls) {
    constexpr float FULL_BELOW = 2;        // metres a second: with more to gain they use the whole throttle
    constexpr float RPM_FOR_SPEED = 1500;  // for each metre a second that they are too slow
    const Bike& bike = self.rider.machine;
    const BikeWheel& rear = bike.wheel[WheelPlace::REAR];
    const float max_rpm = bike.params.max_rpm;
    const float speed = bike.body.speed;
    const float missing = wanted - speed;
    const bool has_grip = self.drive.rear_slip_limit * rear.max_sin_slip_angle > bike.sin_slip_angle && self.cpu.slip_time <= 0;
    if (missing > FULL_BELOW && has_grip) {
        controls.throttle = max_rpm * throttleShare(self);
    } else if (missing > 0 && has_grip) {
        controls.throttle = RR_clampF(bike.rpm + missing * RPM_FOR_SPEED, IDLE_RPM, max_rpm);
    } else {
        controls.throttle = easedThrottle(bike);
    }
    const bool is_worth_it = -missing > RR_maxF(0.5f, wanted * 0.04f);
    if (is_worth_it && canBrake(self)) {
        controls.held.set(RideButton::BRAKE, true);
    }
}

// --- Bends ---

// How fast they may ride now for all bends that they see. Of the line that they follow, not of the road's middle.
float speedForBends(const CpuRider& self, const RoadAhead& road, float offset) {
    constexpr std::size_t REACH = 2;  // spots before and behind one, for the circle through the three
    const std::span<const RoadSpot> spots = road.spots();
    const float side_accel = self.rider.machine.grip * gravityOn(self);
    float most = NO_SPEED;
    for (std::size_t i = REACH; i + REACH < spots.size(); i++) {
        const Vec2f before = spots[i - REACH].at(offset);
        const Vec2f there = spots[i].at(offset);
        const Vec2f after = spots[i + REACH].at(offset);
        const Vec2f a = RR_vec2Sub(there, before);
        const Vec2f b = RR_vec2Sub(after, there);
        const Vec2f c = RR_vec2Sub(after, before);
        const float sides = RR_vec2Length(a) * RR_vec2Length(b) * RR_vec2Length(c);
        const float curvature = sides > 0 ? 2 * std::fabs(a.x * b.y - a.y * b.x) / sides : 0;
        if (curvature < 0.0005f) {
            continue;
        }
        const float in_bend = std::sqrt(side_accel / curvature);
        most = RR_minF(most, speedToBrake(self, in_bend, spots[i - REACH].dist));
    }
    return most;
}

// --- What is in the way ---

struct Thing {
    float along = 0;  // metres ahead of them
    float side = 0;   // to the right of the road's middle
    float along_speed = 0, side_speed = 0;
    float half_width = 0, half_length = 0;
};

// All that is on the road ahead or beside them.
std::vector<Thing> thingsAhead(const CpuRider& self, const RoadAhead& road, const Aim& goes_for) {
    constexpr float BEHIND = 3;
    constexpr float BESIDE_ROAD = 4;
    constexpr float OTHER_LEVEL = 5;   // metres up or down: on a bridge above them, for example
    constexpr float BIKE_HALF = 0.5f, BIKE_HALF_LENGTH = 1.2f;
    const World& world = self.ride.world;
    const Vec3f own = self.rider.machine.body.pos;
    const float farthest = road.spots().back().dist;
    std::vector<Thing> things;
    // `car`: a free one may lie across the road.
    const auto add = [&](const Vec3f& pos, const Vec3f& vel, float half_width, float half_length, const Vehicle* car = nullptr) {
        const Vec2f place = RR_vec3ToVec2(pos);
        const float away = RR_vec2Distance(place, RR_vec3ToVec2(own));
        if (away > farthest || std::fabs(pos.z - own.z) > OTHER_LEVEL + away * 0.15f) {
            return;
        }
        const RoadSpot& spot = road.nearestTo(place);
        Thing thing;
        thing.along = spot.dist + spot.alongOf(place);
        thing.side = spot.offsetOf(place);
        if (thing.along < -BEHIND || thing.side < -spot.left - spot.left_side - BESIDE_ROAD || thing.side > spot.right + spot.right_side + BESIDE_ROAD) {
            return;
        }
        const Vec2f speed = RR_vec3ToVec2(vel);
        thing.along_speed = RR_vec2Dot(speed, spot.along);
        thing.side_speed = RR_vec2Dot(speed, spot.toRight());
        thing.half_width = half_width;
        thing.half_length = half_length;
        if (car != nullptr && car->is_free) {
            const Extents extents = extentsOf(*car, car->body.axes.x, spot.along);
            thing.half_width = extents.across;
            thing.half_length = extents.along;
        }
        things.push_back(thing);
    };
    for (const auto [id, rider] : world.riders) {
        if (!isOutside(rider) || &rider == &self.rider || (goes_for.kind == AimKind::RIDER && goes_for.rider == id)) {
            continue;
        }
        add(rider.machine.body.pos, rider.machine.body.vel, BIKE_HALF, BIKE_HALF_LENGTH);
        if (!rider.body.on_bike) {
            add(rider.body.body.pos, rider.body.body.vel, BIKE_HALF, BIKE_HALF);
        }
    }
    for (const auto [id, vehicle] : world.vehicles) {
        if (vehicle.is_driving && !(goes_for.kind == AimKind::VEHICLE && goes_for.vehicle == id)) {
            add(vehicle.body.pos, vehicle.body.vel, vehicle.width * 0.5f, vehicle.length * 0.5f, &vehicle);
        }
    }
    for (const auto [id, person] : world.people) {
        if (person.isUpright() && !(goes_for.kind == AimKind::PERSON && goes_for.person == id)) {
            add(person.body.pos, person.body.vel, BIKE_HALF, BIKE_HALF);
        }
    }
    for (const Obstacle& obstacle : world.race.obstacles) {
        if (std::fabs(obstacle.pos.x - own.x) < farthest && std::fabs(obstacle.pos.y - own.y) < farthest) {
            add({obstacle.pos.x, obstacle.pos.y, own.z}, {}, obstacle.radius, obstacle.radius);
        }
    }
    return things;
}

// One of them, once it is clear when they would pass it.
struct Passing {
    const Thing* thing;
    float from, to;  // seconds
    float reach;     // metres along the road at which the two would touch
};

// Whatever they meet in the next seconds.
std::vector<Passing> passingsOf(const std::vector<Thing>& things, float speed, float own_half_length, float look) {
    std::vector<Passing> passings;
    passings.reserve(things.size());
    for (const Thing& thing : things) {
        const float closing = speed - thing.along_speed;
        const float reach = thing.half_length + own_half_length;
        float from = 0, to = 0;
        if (std::fabs(closing) > 0.5f) {
            from = (thing.along - reach) / closing;
            to = (thing.along + reach) / closing;
            if (from > to) {
                std::swap(from, to);
            }
        } else if (std::fabs(thing.along) < reach) {
            to = 1;
        } else {
            continue;
        }
        if (to < 0 || from > look) {
            continue;
        }
        from = RR_maxF(from, 0);
        passings.push_back({&thing, from, RR_minF(to, from + 1), reach});
    }
    return passings;
}

struct WayThrough {
    float offset = 0;
    float speed = NO_SPEED;  // that is still all right for it
};

// Tries lines side by side across the road, and takes the one that costs the least: what they would hit, what they would pass
// closely, and how far it is from where they want to ride.
WayThrough findWayThrough(const CpuRider& self, const RoadAhead& road, const WayPlan& plan) {
    constexpr float STEP = 0.6f;
    constexpr float LOOK = 4.5f;          // seconds
    constexpr float SIDE_SPEED = 2.6f;    // with which they change to another line
    constexpr float SIDE_DELAY = 0.35f;   // until the bike leans
    constexpr float OWN_HALF = 0.5f, OWN_HALF_LENGTH = 1.5f;
    constexpr float TOUCHES = 0.35f;      // metres between them: less counts as a hit
    constexpr float CLOSE = 1.6f;
    constexpr float HIT_COST = 100, CLOSE_COST = 8, SHOULDER_COST = 4, CHANGE_COST = 0.15f;
    constexpr float GAP = 4;              // metres that they stay behind what they can't pass
    const std::vector<Thing> things = thingsAhead(self, road, plan.goes_for);
    WayThrough best = {.offset = plan.offset};
    if (things.empty()) {
        return best;
    }
    const RoadSpot& here = road.here();
    const float own = here.offsetOf(placeOnMap(self.rider));
    const float speed = RR_maxF(self.rider.machine.body.speed, 1);
    const float margin = self.drive.edge_margin * 0.5f;
    // The narrowest place that comes soon.
    float left = here.left, right = here.right, left_side = here.left_side, right_side = here.right_side;
    for (const RoadSpot& spot : road.spots()) {
        if (spot.dist > speed * 2) {
            break;
        }
        left = RR_minF(left, spot.left);
        right = RR_minF(right, spot.right);
        left_side = RR_minF(left_side, spot.left_side);
        right_side = RR_minF(right_side, spot.right_side);
    }
    const std::vector<Passing> passings = passingsOf(things, speed, OWN_HALF_LENGTH, LOOK);
    float best_cost = std::numeric_limits<float>::max();
    const auto try_line = [&](float line) {
        const float seconds_to_line = SIDE_DELAY + std::fabs(line - own) / SIDE_SPEED;
        float cost = std::fabs(line - plan.offset) + CHANGE_COST * std::fabs(line - own);
        cost += SHOULDER_COST * RR_maxF(RR_outsideRange(line, -left, right), 0) + (line < -left || line > right ? SHOULDER_COST : 0);
        float most_speed = NO_SPEED;
        for (const auto& [passed, from, to, reach] : passings) {
            if (!(cost < best_cost)) {
                return;  // it only gets more
            }
            const Thing& thing = *passed;
            float space = std::numeric_limits<float>::max();
            for (const float time : {from, (from + to) * 0.5f, to}) {
                const float own_side = own + (line - own) * RR_minF(time / seconds_to_line, 1);
                const float other_side = thing.side + thing.side_speed * RR_minF(time, 1.5f);
                space = RR_minF(space, std::fabs(own_side - other_side) - thing.half_width - OWN_HALF);
            }
            const float soon = 1 - from / LOOK;
            if (space < TOUCHES) {
                cost += HIT_COST * (0.2f + soon);
                // Those beside or behind them are no reason to brake: the two would wait for each other.
                if (thing.along > OWN_HALF_LENGTH) {
                    const float free = thing.along - reach - GAP;
                    const float then = RR_maxF(thing.along_speed, 0);
                    most_speed = RR_minF(most_speed, free > 0 ? speedToBrake(self, then, free) : then * 0.95f);
                }
            } else if (space < CLOSE) {
                cost += CLOSE_COST * soon * (CLOSE - space) / CLOSE;
            }
        }
        if (cost < best_cost) {
            best_cost = cost;
            best = {line, most_speed};
        }
    };
    try_line(plan.offset);
    const float last = right + right_side - margin;
    for (float line = -left - left_side + margin; line <= last; line += STEP) {
        try_line(line);
    }
    return best;
}

}  // namespace

float speedToBrake(const CpuRider& self, float then, float dist) { return std::sqrt(then * then + 2 * brakePower(self) * RR_maxF(dist, 0)); }

float headingAlong(const Rider& rider, const Vec2f& along) { return RR_vec2Dot(RR_vec3ToVec2(rider.machine.forward_axis), along); }

RoadAhead lookAhead(const CpuRider& self, bool is_backward) {
    constexpr float LEAST = 60;
    constexpr float SECONDS = 2;
    const float speed = self.rider.machine.body.speed;
    const float to_stop = speed * speed / (2 * brakePower(self));
    return {self.ride.path, placeOf(self.rider), is_backward, RR_maxF(LEAST, to_stop + speed * SECONDS)};
}

RideControls rideAlong(CpuRider& self, const RoadAhead& road, const WayPlan& plan) {
    constexpr float AHEAD_SECONDS = 0.65f;
    constexpr float LEAST_AHEAD = 7;
    constexpr float MOST_CHANGE = 1.8f;  // metres to the side that they steer for at once
    WayPlan now = plan;
    if (plan.dodges) {
        const WayThrough way = findWayThrough(self, road, plan);
        now.offset = way.offset;
        now.speed = RR_minF(now.speed, way.speed);
    }
    const float own = road.here().offsetOf(placeOnMap(self.rider));
    const RoadSpot ahead = road.spotAt(RR_maxF(self.rider.machine.body.speed * AHEAD_SECONDS, LEAST_AHEAD));
    self.cpu.wanted_offset = now.offset;
    RideControls controls;
    controls.steer.x = leanFor(self, curveTo(self.rider, ahead.at(own + RR_clampF(now.offset - own, -MOST_CHANGE, MOST_CHANGE))));
    setSpeed(self, RR_minF(now.speed, speedForBends(self, road, own)), controls);
    return controls;
}

RideControls rideStraight(CpuRider& self, const Vec2f& to, float speed) {
    constexpr float NEAR_ENOUGH = 1.5f;
    constexpr float TURN_SPEED = 6;
    const Rider& rider = self.rider;
    Vec2f along = RR_vec3ToVec2(rider.machine.forward_axis);
    RR_vec2Normalize(along);
    const Vec2f way = RR_vec2Sub(to, placeOnMap(rider));
    float curvature = curveTo(rider, to);
    const float side = static_cast<float>(RR_signI(along.x * way.y - along.y * way.x));
    // The middle of the tightest circle to that side: nothing inside of it can be reached.
    const Vec2f middle = {-along.y * side * TIGHTEST_CURVE, along.x * side * TIGHTEST_CURVE};
    if (RR_vec2Distance(way, middle) < TIGHTEST_CURVE - NEAR_ENOUGH) {
        curvature = 0;
    }
    RideControls controls;
    controls.steer.x = leanFor(self, curvature);
    const float side_accel = self.rider.machine.grip * gravityOn(self) * 0.6f;
    const float in_curve = std::sqrt(side_accel / RR_maxF(std::fabs(curvature), 0.0001f));
    setSpeed(self, RR_minF(speed, RR_maxF(in_curve, TURN_SPEED)), controls);
    return controls;
}

RideControls rideCircle(CpuRider& self, float side, float speed) {
    RideControls controls;
    controls.steer.x = leanFor(self, -side / TIGHTEST_CURVE);
    setSpeed(self, speed, controls);
    return controls;
}

RideControls standStill(CpuRider& self) {
    RideControls controls;
    controls.steer.x = leanFor(self, 0);
    controls.throttle = IDLE_RPM;
    const Bike& bike = self.rider.machine;
    // Held all the time, or the engine would push them on.
    controls.held.set(RideButton::BRAKE, bike.wheel[WheelPlace::FRONT].state != WheelState::SLIDING || bike.body.speed < 5);
    return controls;
}
