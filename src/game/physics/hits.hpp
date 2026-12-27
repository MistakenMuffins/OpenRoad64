// What a hit does to a rider: bikes that ram them, and blows with weapons, fists and feet. From the decomp's
// src/physics/collide_game.c. Who meets whom is in collisions.hpp, the moves are in attack.hpp.
#pragma once

#include "game/physics/ride.hpp"

// --- Bikes and bodies ---

// The attacker's bike lands on the victim, who loses health by it and may be knocked out. With an impulse of
// 0 it only notes who is to blame if he crashes soon.
void RR_racerRamRider(Ride& ride, Rider& attacker, Rider& victim, float impulse);
// Notes who is to blame if the victim crashes soon, unless somebody is already.
void RR_racerNoteBump(const Rider& attacker, Rider& victim);

// --- Blows: these look whether one can hit now (blow_live) and hasn't yet ---

// The weapons of both first: an empty hand that punches takes the other one's weapon. Then a's blow on b, and then b's
// on a. Both count, also in the same step, and even if the first one knocks b out.
void blowsBetween(Ride& ride, Rider& a, Rider& b);
// A short kick pushes the bike over, and a weapon can jam its front wheel.
void blowOnBike(Ride& ride, Rider& attacker, Rider& victim);

// Whether a blow of theirs would hurt somebody now.
bool canStrike(const Ride& ride, const Rider& attacker);
// On somebody on foot. Only if canStrike().
void strikePerson(Ride& ride, Rider& attacker, PersonId id);

// --- Parts of it ---

// Takes health, or stuns or blinds the victim for so many seconds.
void RR_attackHitRacer(Ride& ride, Rider& attacker, Rider& victim, float damage);
void RR_racerJamWheel(Ride& ride, Rider& attacker, Rider& victim);
// The attacker is to blame if the victim crashes soon.
void RR_racerNoteBikeBlow(const Rider& attacker, Rider& victim);
void RR_riderTakeWeapon(Ride& ride, Rider& taker, Rider& loser, Weapon weapon);
