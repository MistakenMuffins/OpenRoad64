// Loose objects: they fall, bounce, tumble and come to rest, and vehicles push them away. What bikes and bodies do to them is in
// physics/collisions.cpp. Two of them go through each other.
#pragma once

#include "game/physics/ride.hpp"
#include "game/things/moving_object.hpp"

// A step of one of them.
void moveLoose(Ride& ride, ObjectId id, MovingObject& object);
// Somebody hits it there: the push that it gets.
void pushLoose(const ObjectKind& kind, MovingObject& object, const Vec3f& place, const Vec3f& impulse);
