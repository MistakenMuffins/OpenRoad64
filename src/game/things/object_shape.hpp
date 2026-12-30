// How large a moving object is for whoever hits it: the box or the post of its kind, upright, times its scale.
#pragma once

#include "game/physics/collide.hpp"
#include "game/things/moving_object.hpp"

// How its kind collides. One that has only some pieces of its model is a box as large as those, with its own place in the middle.
ObjectKind shapeOf(const std::vector<ObjectKind>& kinds, const MovingObject& object);
// All others take what that gives. Whether anybody can touch it at all.
bool canBeHit(const MovingObject& object, const ObjectKind& kind);
Wall boxOf(const ObjectKind& kind, const MovingObject& object, const Vec3f& pos);
Post postOf(const ObjectKind& kind, const MovingObject& object, const Vec3f& pos);
// How far it is from its foot to its corners, seen from above.
float reachOf(const ObjectKind& kind, const MovingObject& object);
// What a loose one weighs, by its size.
float massOf(const ObjectKind& kind, const MovingObject& object);
