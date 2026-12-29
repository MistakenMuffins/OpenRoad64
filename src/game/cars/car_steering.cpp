#include "game/cars/car_steering.hpp"

#include <cmath>

#include "game/core/angles.hpp"
#include "game/core/numbers.hpp"

namespace {

// Of what the tires can hold in a bend, and of what the brakes can do: as usual, and of somebody in a hurry.
constexpr float GRIP_SHARE = 0.65f, HURRY_GRIP = 0.8f;
constexpr float BRAKING_SHARE = 0.55f, HURRY_BRAKING = 0.75f;

float leastRadius(const CarSelf& self) { return turnRadius(self.car, self.tuning, 0); }

}  // namespace

void steerCurve(const CarSelf& self, float curvature, CarControls& controls) {
    const CarMotion& motion = self.car.state.motion;
    const float most = self.tuning.most_steer;
    const float wanted = RR_clampF(consoleAtan(curvature * self.car.wheelbase), -most, most);
    // How much of its angle the wheel gives now. The faster a car, the less. If the last step doesn't show it, about this much.
    const float last = -motion.controls.steer * most;
    float share = 1 / (1 + std::fabs(self.speed()) * 0.08f);
    if (std::fabs(last) > 0.05f && last * motion.steer_angle > 0) {
        share = RR_clampF(motion.steer_angle / last, share * 0.5f, 1);
    }
    controls.steer = RR_clampF(-wanted / (most * share), -1, 1);
}

bool isInsideCircle(const CarSelf& self, const Vec2f& to) {
    constexpr float NEAR_ENOUGH = 1;  // metres
    const float radius = leastRadius(self) * 1.15f;
    const Vec2f front = self.front();
    const Vec2f way = RR_vec2Sub(to, self.pos());
    const float side = front.x * way.y - front.y * way.x < 0 ? -1.0f : 1.0f;
    const Vec2f middle = {-front.y * side * radius, front.x * side * radius};
    return RR_vec2Distance(way, middle) < radius - NEAR_ENOUGH;
}

float limited(const CarSelf& self, float speed) { return self.orders.most_speed > 0 ? RR_minF(speed, self.orders.most_speed) : speed; }

float slowness(const CarSelf& self) {
    constexpr float USUAL = 3;  // metres a second, when it turns or backs off
    float slowest = USUAL;
    for (const float ordered : {self.orders.speed, self.orders.most_speed}) {
        slowest = ordered > 0 ? RR_minF(slowest, ordered) : slowest;
    }
    return USUAL / slowest;
}

void setSpeed(const CarSelf& self, float wanted, CarControls& controls) {
    constexpr float HOLDS = 0.1f;        // of the throttle, against what slows it down by itself
    constexpr float PER_METRE = 0.45f;   // more for each metre a second that it is too slow
    constexpr float BRAKE_SECONDS = 0.35f;  // in which it wants to be down to that speed
    wanted = limited(self, wanted);
    const float too_fast = RR_minF(0.4f, wanted * 0.2f);  // before it brakes
    const float speed = self.speed();
    const float missing = wanted - speed;
    if (wanted < 0.2f || speed < -0.5f) {
        controls.brake = 1;
    } else if (missing > -too_fast) {
        controls.throttle = RR_clampF(HOLDS + missing * PER_METRE, 0, 1);
    } else {
        controls.brake = RR_clampF((-missing - too_fast) / (self.tuning.braking * BRAKE_SECONDS), 0, 1);
    }
}

void setSpeedBack(const CarSelf& self, float wanted, CarControls& controls) {
    wanted = limited(self, wanted);
    const float speed = -self.speed();
    if (speed < -0.5f) {
        controls.brake = 1;
        return;
    }
    controls.reverses = true;
    if (speed > wanted + 0.5f) {
        controls.brake = 0.4f;
    } else {
        controls.throttle = RR_clampF((wanted - speed) * 0.6f, 0, 1);
    }
}

CarControls standStill(const CarSelf& self) {
    CarControls controls;
    controls.brake = 1;
    steerCurve(self, 0, controls);
    return controls;
}

float softBraking(const CarSelf& self) { return self.tuning.braking * (self.isInHurry() ? HURRY_BRAKING : BRAKING_SHARE); }

float speedToBrake(const CarSelf& self, float then, float dist) { return std::sqrt(then * then + 2 * softBraking(self) * RR_maxF(dist, 0)); }

float speedInCurve(const CarSelf& self, float curvature) {
    constexpr float SLOWEST = 3;  // there is no bend that it couldn't take like that
    const float bend = std::fabs(curvature);
    return bend > 0.0002f ? RR_maxF(std::sqrt(self.tuning.grip * (self.isInHurry() ? HURRY_GRIP : GRIP_SHARE) / bend), SLOWEST) : NO_LIMIT;
}

float speedToReach(const CarSelf& self, const Vec2f& place) {
    const Vec2f course = self.course();
    const Vec2f way = RR_vec2Sub(place, self.pos());
    const float side = course.x * way.y - course.y * way.x;
    return speedInCurve(self, 2 * side / RR_maxF(RR_vec2Dot(way, way), 1));
}

// Of the circles through three spots each.
float speedForBends(const CarSelf& self, const CarRoad& road, const CarLine& line, float shift) {
    constexpr std::size_t REACH = 2;  // spots before and behind one
    const std::span<const CarSpot> spots = road.spots();
    const auto place_at = [&](std::size_t i) { return spots[i].at(line.at(spots[i]) + shift); };
    float most = NO_LIMIT;
    for (std::size_t i = REACH; i + REACH < spots.size(); i++) {
        const Vec2f a = RR_vec2Sub(place_at(i), place_at(i - REACH));
        const Vec2f b = RR_vec2Sub(place_at(i + REACH), place_at(i));
        const Vec2f c = RR_vec2Add(a, b);
        const float sides = RR_vec2Length(a) * RR_vec2Length(b) * RR_vec2Length(c);
        const float curvature = sides > 0 ? 2 * (a.x * b.y - a.y * b.x) / sides : 0;
        const float in_bend = speedInCurve(self, curvature);
        if (in_bend < most) {
            most = RR_minF(most, speedToBrake(self, in_bend, spots[i - REACH].dist));
        }
    }
    return most;
}

// It looks for a place on its line some way ahead and takes the circle that leads there. The nearer that place the closer it keeps
// to the line; too near and it swings to and fro, as its wheels take some time.
float curvatureAlong(const CarSelf& self, const CarRoad& road, const CarLine& line, float shift) {
    constexpr float AHEAD_SECONDS = 0.7f;
    constexpr float SIDE_GRIP = 0.3f;  // of the grip, for changing its line: more would make it slide
    const float speed = RR_maxF(self.speed(), 0);
    const float ahead = self.car.wheelbase + 2 + speed * AHEAD_SECONDS;
    const float most_across = self.way.tries > 0 ? 2.0f : 0.8f;  // for each metre ahead: whoever is stuck tries it with more
    const float most_change = RR_clampF(SIDE_GRIP * self.tuning.grip * ahead * ahead / (2 * RR_maxF(speed * speed, 1)), 0.5f, ahead * most_across);
    const float own = road.here().offsetOf(self.pos()) - line.at(road.here());
    const CarSpot spot = road.spotAt(ahead);
    const Vec2f to = spot.at(line.at(spot) + own + RR_clampF(shift - own, -most_change, most_change));

    const Vec2f course = self.course();
    const Vec2f way = RR_vec2Sub(to, self.pos());
    const float dist = RR_maxF(RR_vec2Length(way), 0.5f);
    const float to_left = (course.x * way.y - course.y * way.x) / dist;
    const float tightest = 1 / leastRadius(self);
    if (RR_vec2Dot(course, way) < 0) {
        return to_left < 0 ? -tightest : tightest;  // it is behind
    }
    return RR_clampF(2 * to_left / dist, -tightest, tightest);
}

float shareOfChange(float seconds) {
    constexpr float BEGINS = 0.3f, TAKES = 2.2f;
    return RR_clampF((seconds - BEGINS) / TAKES, 0, 1);
}
