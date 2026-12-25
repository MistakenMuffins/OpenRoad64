// All collisions of a step: which riders and things are near each other, and what a hit does to them. From
// the decomp's src/physics/collide_game.c. The tests themselves are in collide.hpp.
//
// The order of all tests matters: each one adds to the impulses that the next one finds. It is the
// original's, for any number of riders.
//
// Not here yet, as they come with the attacks, the traffic and the people on the road: blows and weapons
// (RR_racerJamWheel among them), props, vehicles and pickups.
#pragma once

#include "game/physics/ride.hpp"

// From this impulse on it is a crash: the bike goes down (Bike::hit_hard), and the original's controller
// shakes.
constexpr float HARD_HIT = 100;

// Once a step, before the forces are added up: first everybody against what stands still, then against each
// other. It only adds to the impulses and forces. At the end the bikes get the pushes on those who ride them.
void RR_collideAll(Ride& ride);
void RR_collideStaticAll(Ride& ride);
void RR_collideMovingAll(Ride& ride);

// --- One pair. Both have to be in the World ---

void RR_collideBikeBike(Ride& ride, Rider& a, Rider& b);
void RR_collideBikeRider(Ride& ride, Rider& biker, Rider& victim);  // the bike of one, the body of the other
void RR_collideRiderRider(Ride& ride, Rider& a, Rider& b);

// --- What a hit does ---

// The attacker's bike lands on the victim, who loses health by it and may be knocked out. With an impulse of
// 0 it only notes who is to blame if he crashes soon.
void RR_racerRamRider(Ride& ride, Rider& attacker, Rider& victim, float impulse);
// Notes who is to blame if the victim crashes soon, unless somebody is already.
void RR_racerNoteBump(const Rider& attacker, Rider& victim);

// --- Before the tests ---

void RR_nearestRacersReset(World& world);
// The bike is on top of nothing until a test says so.
void RR_bikeClearTops(Bike& bike);
