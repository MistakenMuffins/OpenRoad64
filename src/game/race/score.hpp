// Points for knocking others out or making them crash, in the modes that count them. From the decomp's
// src/race/race_event.c.
#pragma once

#include "game/physics/ride.hpp"

void RR_scoreKnockout(Ride& ride, Rider& hitter, Rider& victim);
void RR_scoreCrash(Ride& ride, Rider& hitter, Rider& victim);
// In a game of tag: who runs over the one who is it, passes it on.
void RR_tagPass(Ride& ride, Rider& from, Rider& to);
// In any case.
void passTag(Ride& ride, Rider& from, Rider& to);
// Points for a person on foot who was hit, in the mode for that.
void RR_scorePedHit(const Ride& ride, Rider& hitter);
// The police have him: he is out of the race.
void bustRider(Ride& ride, Rider& victim, const Rider& cop);
// The same by a mod's word: nobody did it, and he falls.
void bustByMod(Ride& ride, Rider& victim);
