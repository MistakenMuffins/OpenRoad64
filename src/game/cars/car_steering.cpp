#include "game/cars/car_steering.hpp"

#include <cmath>

#include "game/core/angles.hpp"
#include "game/core/numbers.hpp"

namespace {

// Of what the tires can hold in a bend, and of what the brakes can do: as usual, and of somebody in a hurry.
constexpr float GRIP_SHARE = 0.65f, HURRY_GRIP = 0.8f;
constexpr float BRAKING_SHARE = 0.55f, HURRY_BRAKING = 0.75f;
constexpr float BRAKE_SECONDS = 0.35f;  // in which it wants to be down to a speed

// For each metre a second that it is too slow some more. Where that isn't enough, on soft ground or uphill, ever more until it is.
float throttleFor(const CarSelf& self, float missing, float wanted, bool is_back) {
    constexpr float HOLDS = 0.1f;        // of the throttle, against what slows it down by itself
    constexpr float PER_METRE = 0.45f;
    constexpr float MORE = 0.6f;         // each second
    const float usual = RR_clampF(HOLDS + missing * PER_METRE, 0, 1);
    const CarControls& last = self.car.state.motion.controls;
    if (missing < wanted * 0.1f || last.reverses != is_back) {
        return usual;
    }
    return RR_clampF(last.throttle + MORE * self.seconds(), usual, 1);
}

// How hard its weight pulls it on, driving that way.
float downhillPull(const CarSelf& self, float way) {
    constexpr float ROLLS = 1;  // metres a second and second: less than that only makes up for what slows it down by itself
    const float pull = -way * self.ride.tuning().gravity * self.car.body.axes_next.x.z;
    return pull > ROLLS ? pull : 0;
}

float leastRadius(const CarSelf& self) { return turnRadius(self.car, self.tuning, 0); }

}  // namespace

void steerCurve(const CarSelf& self, float curvature, CarControls& controls) {
    const CarMotion& motion = self.car.state.motion;
    const float most = self.tuning.most_steer;
    float wanted = RR_clampF(consoleAtan(curvature * self.car.wheelbase), -most, most);
    // Turned further than this away from where they go the front wheels only slide, and hold less.
    constexpr float MOST_SLIP = 0.2f;  // radians
    constexpr float FROM_SPEED = 2;
    if (self.speed() > FROM_SPEED) {
        const Body& body = self.car.body;
        const float aside = RR_vec3Dot(body.vel, body.axes_next.y) + body.ang_vel.z * self.car.wheelbase * 0.5f;
        const float going = consoleAtan2(aside, self.speed());
        wanted = RR_clampF(RR_clampF(wanted, going - MOST_SLIP, going + MOST_SLIP), -most, most);
    }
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

    wanted = limited(self, wanted);
    const float hill = downhillPull(self, 1);
    const float too_fast = hill > 0 ? 0 : RR_minF(0.4f, wanted * 0.2f);  // before it brakes
    const float speed = self.speed();
    const float missing = wanted - speed;
    if (wanted < 0.2f || speed < -0.5f) {
        controls.brake = 1;
    } else if (missing > -too_fast) {
        controls.throttle = throttleFor(self, missing, wanted, false);
    } else {
        // Downhill it also has to hold against its weight.
        controls.brake = RR_clampF((hill + (-missing - too_fast) / BRAKE_SECONDS) / self.tuning.braking, 0, 1);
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
    const float hill = downhillPull(self, -1);
    const float too_fast = speed - wanted - (hill > 0 ? 0 : RR_minF(0.5f, wanted * 0.5f));
    if (too_fast > 0) {
        controls.brake = RR_clampF((hill + too_fast / BRAKE_SECONDS) / self.tuning.braking, 0, 1);
    } else {
        controls.throttle = throttleFor(self, wanted - speed, wanted, true);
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
    const float ahead = self.car.wheelbase * 0.6f + 2 + speed * AHEAD_SECONDS;
    const float most_across = self.way.tries > 0 ? 2.0f : 0.8f;  // for each metre ahead: whoever is stuck tries it with more
    const float side_push = SIDE_GRIP * self.tuning.grip;
    const float seconds = ahead / RR_maxF(speed, 1);
    const Vec2f course = self.course();
    const float own = road.here().offsetOf(self.pos()) - line.at(road.here());
    // To the side it gets as fast as it can still slow down until it is there, and it doesn't turn away from the road harder than that. Back along the road it always turns.
    const float missing = shift - own;
    const float fastest_side = std::sqrt(2 * side_push * std::fabs(missing));
    const float wanted = RR_clampF(missing, -fastest_side * seconds, fastest_side * seconds);
    const float going = ahead * RR_vec2Dot(course, road.here().toRight());
    const float most_change = RR_maxF(side_push * seconds * seconds * 0.5f, 0.5f);
    const float change = RR_clampF(RR_clampF(wanted, RR_minF(going, 0) - most_change, RR_maxF(going, 0) + most_change), -ahead * most_across, ahead * most_across);
    const CarSpot spot = road.spotAt(ahead);
    const Vec2f to = spot.at(line.at(spot) + own + change);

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
