// What stands still in the world and can be hit: how large it is for whoever runs into it, and which of it is near a place. The bikes'
// and the bodies' collisions (collisions.hpp) and those of free cars (cars/car_solids.hpp) go by the same.
#pragma once

#include "assets/world_map.hpp"
#include "game/physics/collide.hpp"

// The world's cells have 8 by 8 squares each, which know what is in them. Their numbers here count over the whole world.
constexpr float STATIC_SQUARE_SIZE = 31.25f;  // metres
constexpr int NO_STATIC_SQUARE = -1;          // outside of the world

// The number of the square that a place is in, along one of its two coordinates.
int staticSquareAt(const WorldMap& map, float place);
// The same, but outside of the world the square at its edge.
int nearestStaticSquare(const WorldMap& map, float place);

// The middle of the floor of what is hit, for a thing at `position`.
Vec3f hitFootOf(const ObjectKind& kind, const Vec3f& position, const Quat& rotation, const Vec3f& scale = {1, 1, 1});
// The box around something that stands around. a and b are the lower corners of its front side.
Wall boxOf(const ObjectKind& kind, const Vec3f& position, const Quat& rotation, const Vec3f& scale = {1, 1, 1});
// A tree, a lamp post and the like. Only for a kind that isn't a box.
Post postOf(const ObjectKind& kind, const SceneryItem& item);
Post postOf(const ObjectKind& kind, const PlacedObject& object);
