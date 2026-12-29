#include "game/cars/car_turn.hpp"

#include <cmath>

#include "game/cars/car_others.hpp"
#include "game/cars/car_steering.hpp"
#include "game/cars/car_stuck.hpp"
#include "game/core/numbers.hpp"

namespace {

constexpr float FORWARD_SPEED = 5;  // metres a second
constexpr float BACKWARD_SPEED = 3;

// So far beside the road's middle an end of the car may come. A long one needs some of the ground beside a narrow road.
float roomBeside(const CarSelf& self, float width, float shoulder) {
    constexpr float ON_GROUND = 0.5f;
    constexpr float MOST_SHOULDER = 2;
    return width + ON_GROUND + RR_minF(shoulder, MOST_SHOULDER) + RR_maxF(self.car.length - 6, 0) * 0.4f;
}

}  // namespace

void beginTurn(CarSelf& self) {
    if (!self.hasRoad() || isTurning(self.way.move)) {
        return;
    }
    const CarRoad road(self, 0);
    const CarSpot& here = road.here();
    const float own = here.offsetOf(self.pos());
    beginMove(self.way, CarMove::WAITS_TO_TURN);
    self.way.move_side = here.left + own >= here.right - own ? -1 : 1;
    self.way.turn_time = 0;
    self.way.is_against = !self.way.is_against;
    self.way.next_ends = {NO_END, NO_END, NO_END};
}

CarControls turnRound(CarSelf& self) {
    constexpr float LOOKS_THERE = 0.6f;
    constexpr float LONGEST = 40;  // seconds for all of it
    CarWay& way = self.way;
    const CarRoad road(self, 0);
    const CarSpot& here = road.here();
    const Vec2f front = self.front();
    const float speed = self.speed();
    way.turn_time += self.seconds();
    CarControls controls;

    if (way.move == CarMove::WAITS_TO_TURN) {
        constexpr float FREE_METRES = 12;
        constexpr float FREE_SECONDS = 2.5f;
        constexpr float LONGEST_WAIT = 8;
        // Until then it goes on beside the road's middle as it is.
        const Vec2f back = {-here.along.x, -here.along.y};
        steerCurve(self, (front.x * back.y - front.y * back.x) / self.car.wheelbase, controls);
        setSpeed(self, hasRoom(self, false, 3 + speed) ? FORWARD_SPEED * 0.8f : 0, controls);
        const bool is_slow = speed < FORWARD_SPEED + 1;
        const bool waits = self.orders.minds_others && way.move_time < LONGEST_WAIT;
        if (is_slow && (!waits || !isAnybodyNear(self, self.pos(), self.car.body.pos_next.z, FREE_METRES, FREE_SECONDS, false))) {
            beginMove(way, CarMove::TURNS_FORWARD);
        }
        return controls;
    }

    const bool has_failed = way.turn_time > LONGEST * slowness(self);
    if (RR_vec2Dot(front, here.along) > LOOKS_THERE || has_failed) {
        beginMove(way, CarMove::NONE);
        if (has_failed) {
            giveUpTurn(self);
        }
        steerCurve(self, 0, controls);
        return controls;
    }

    // To and fro: each time until that end of the car comes to the edge of the road, or it can't go on. Where it can't go the other way
    // it goes on over the edge, or it would never get anywhere.
    constexpr float BLOCKED_SECONDS = 1;
    constexpr float LONGEST_GO = 8;
    const bool is_backward = way.move == CarMove::TURNS_BACKWARD;
    const float half = self.car.length * 0.5f + speed * speed / (2 * self.tuning.braking);
    const float to_end = is_backward ? -half : half;
    const float now = here.offsetOf(self.pos());
    const float end = here.offsetOf({self.pos().x + front.x * to_end, self.pos().y + front.y * to_end});
    const bool is_at_edge = (end > now && end > roomBeside(self, here.right, here.right_side)) || (end < now && end < -roomBeside(self, here.left, here.left_side));
    const bool has_room = hasRoom(self, is_backward, 1 + std::fabs(speed) * 0.5f);
    const bool is_blocked = way.stuck_time > BLOCKED_SECONDS || (!has_room && way.move_time > BLOCKED_SECONDS);
    if ((is_at_edge && way.move_time > 0.3f && hasRoom(self, !is_backward, 2)) || is_blocked || way.move_time > LONGEST_GO * slowness(self)) {
        beginMove(way, is_backward ? CarMove::TURNS_FORWARD : CarMove::TURNS_BACKWARD);
        way.stuck_time = 0;
        controls.brake = 1;
        return controls;
    }
    const float full = static_cast<float>(way.move_side) * (is_backward ? 1.0f : -1.0f) / turnRadius(self.car, self.tuning, 0);
    steerCurve(self, full, controls);
    if (!has_room) {
        controls.brake = 1;
    } else if (is_backward) {
        setSpeedBack(self, BACKWARD_SPEED, controls);
    } else {
        setSpeed(self, FORWARD_SPEED, controls);
    }
    way.stuck_time = has_room && std::fabs(speed) < 0.3f / slowness(self) ? way.stuck_time + self.seconds() : 0;
    return controls;
}
