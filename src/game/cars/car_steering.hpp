// The wheel and the pedals of a free car: what they have to do for a curve or a speed. It goes by what the car really does, as weight
// and grip make something else of it than what was asked for.
#pragma once

#include "game/cars/car_road.hpp"

constexpr float NO_LIMIT = 1000;  // metres a second: faster than any car

// Turns the wheel for a curve of 1 / `curvature` metres, above 0 to the left. In reverse the car then turns the other way.
void steerCurve(const CarSelf& self, float curvature, CarControls& controls);
// Whether no curve leads there: it is too near beside the car, or behind it.
bool isInsideCircle(const CarSelf& self, const Vec2f& to);
// No faster than a mod allows.
float limited(const CarSelf& self, float speed);
// How many times as long everything may take because a mod wants the car to drive slowly: 1 or more.
float slowness(const CarSelf& self);
// Speeds up or slows down to that speed, forwards, but never above CarOrders::most_speed.
void setSpeed(const CarSelf& self, float wanted, CarControls& controls);
// The same backwards.
void setSpeedBack(const CarSelf& self, float wanted, CarControls& controls);
CarControls standStill(const CarSelf& self);

// How hard it brakes when nothing is wrong, in metres a second each second.
float softBraking(const CarSelf& self);
// The speed from which it comes down to `then` in so many metres.
float speedToBrake(const CarSelf& self, float then, float dist);
// How fast it may go round a curve.
float speedInCurve(const CarSelf& self, float curvature);
// The most speed with which it can still turn to that place.
float speedToReach(const CarSelf& self, const Vec2f& place);
// How fast it may drive now for all bends that it sees on its line.
float speedForBends(const CarSelf& self, const CarRoad& road, const CarLine& line, float shift);

// The curve that keeps it on its line, or brings it there: `shift` metres to the right of `line`.
float curvatureAlong(const CarSelf& self, const CarRoad& road, const CarLine& line, float shift);
// How much of the way to another line it has made after so many seconds: 0 to 1.
float shareOfChange(float seconds);
