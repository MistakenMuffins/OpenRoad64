// Makes riders meet each other and the world far more often than the races do, for the tests of the
// collisions.
#pragma once

#include "calls.hpp"

// Moves everything of his by that much.
void moveBike(Bike& bike, const Vec3f& way);
void moveBody(Body& body, const Vec3f& way);
// Puts a bike or a body near a place, with a new speed and now and then in another state.
void throwBike(Random& random, Bike& bike, const Vec3f& place, float most);
void throwBody(Random& random, Body& body, const Vec3f& place, float most);
// Changes who is to blame, the health and what else decides what a hit does.
void varyRider(Call& call, Random& random, Rider& rider);

// A place next to a wall, a sign or something else that the original has loaded now.
Vec3f placeAtSomething(Call& call, Random& random);

// Skips the call if a blow, a person, a vehicle or something to pick up takes part: those come later.
void skipLaterThings(Call& call);
