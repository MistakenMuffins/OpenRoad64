// How the people at the road move. From the decomp's src/world/traffic.c, where they are called props.
//
// They stand for a while, walk along the road for a while, now and then run, and come back. Nobody gets out of the way.
// Whoever is hit hard enough falls, never gets up again and stays there.
#pragma once

#include "game/people/person.hpp"
#include "game/physics/ride.hpp"

// All of them, the oldest first. Takes those out of the race who have left the world.
void movePeople(Ride& ride);

// --- What riders do to them ---

// A blow lands.
void RR_attackHitProp(Ride& ride, Rider& rider, PersonId id, float damage);
// Only the first time counts. `impulse` is how hard, for the event.
void RR_racerRunOverProp(Ride& ride, Rider& rider, PersonId id, float impulse);

// --- What scripts do to them ---

// They walk that way, or run, from the next step on, and later go on as they like. Only on their feet.
void sendWalking(Person& person, WalkKind kind, float heading);
// They stay where they are for so many seconds.
void letStand(Person& person, float seconds);
// They fall by nobody's fault, pushed by that speed in metres a second.
void knockDown(Person& person, const Vec3f& push);

// --- Parts of it ---

void RR_propUpdate(Ride& ride, Person& person);
void RR_propForces(const Ride& ride, Person& person);
void RR_propContactForces(const Ride& ride, Person& person);
void RR_propStandUpright(Person& person);
void RR_propKeepOnGround(const Ride& ride, Person& person);
void RR_propFindGround(const Ride& ride, Person& person);
