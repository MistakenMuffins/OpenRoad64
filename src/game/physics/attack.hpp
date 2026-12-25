// The moves of a rider who attacks, and the body that a weapon, fist or foot has for its collisions. From the decomp's
// src/physics/attack.c. What a blow does to whom it hits is in hits.hpp.
//
// RiderAttack::time runs from 0 to 1 through a move. First comes the windup: a button that is let go within
// combo_window turns a punch, backhand or kick into its short one (a TAP), and one that is held keeps the arm up.
// Letting go starts the blow, which can hit between hit_start and hit_end (blow_live).
//
// The effects of the spray and of what stuns are only looks, and their random numbers are the shower's own. In the
// original they come from the race's row, so there a race runs on differently after a tazer.
#pragma once

#include "game/physics/ride.hpp"

struct Hit;

// The move that a weapon begins with (PUNCH). The one after it goes across to the other side (BACKHAND).
AttackMove RR_attackFirstMove(Weapon weapon);
// How hard the move hits: fists and feet by the move, weapons by the weapon.
void RR_attackSetDamage(const RideTuning& tuning, RiderAttack& attack);

// Starts, holds and ends his moves, and picks the weapon. `steer_x` decides the side if nobody is near.
void RR_riderAttackControls(Ride& ride, Rider& rider, RideButtons held, RideButtons changed, float steer_x);
// Whether the next rider is the one to hit and not the nearest: close, and of another gang, while the nearest is of the
// rider's own.
bool isNearerEnemy(const Rider& rider, const Rider& nearest, const Rider& next);
// The side to hit on: 1 left, -1 right. On the road by who is further to the right, else by where the target is: `way`
// leads there.
float sideTowards(const Rider& rider, const Rider& target, const Vec3f& way);
// Ends the move at once: he is dazed or falls. `can_attack`: whether the next one may begin.
void stopAttack(RiderAttack& attack, bool can_attack);
// Everything as before a race, but for the weapons and what he has picked up.
void resetAttack(RiderAttack& attack);

// The weapon's mass and spheres at the start of a move. It begins where the rider is.
void RR_weaponBodySetup(const RideTuning& tuning, RiderBody& rider);
// Moves it along with the move, for the part of it around the blow.
void RR_weaponBodyUpdate(const RideTuning& tuning, RiderBody& rider);
// The same, if it is time for that.
void moveWeapon(const RideTuning& tuning, RiderBody& rider);

// The push of a blow on the body that it hits, on top of the impulse of the touch. Returns how hard it is.
float RR_attackPushBody(const Ride& ride, const RiderBody& rider, Body& target, const Hit& hit);
// `usual`, or more with a power-up of the rider's own or the race's.
float withPower(const Ride& ride, const RiderAttack& attack, float usual, float doubled, float quadrupled);
