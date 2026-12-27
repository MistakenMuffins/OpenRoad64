// A race from the grid to the end. From the decomp's src/race/race_setup.c and race_over.c.
//
// Whoever moves the race calls these around the riders' own step:
//
//     beginRaceStep(ride);
//     ... collisions, forces, controls, RR_racerFollowPath, RR_bikeUpdate, RR_racerCheckRespawn ...
//     endRaceStep(ride);
//
// Riders may come and go between any two steps: just add them to World::riders or remove them. Whoever is new is
// put on the grid, or later beside the last one in the race.
#pragma once

#include "game/physics/ride.hpp"

void beginRaceStep(Ride& ride);
void endRaceStep(Ride& ride);

// What the countdown shows. GO stays for a while after the start.
enum class CountdownSign : std::uint8_t { NONE, THREE, TWO, ONE, GO };
CountdownSign countdownSign(const World& world);

// --- Parts of it ---

// Everybody's place at the start. `slot` 0 is in front; the original has up to 14, and it goes on backwards along the road for more.
struct GridPlace {
    Vec2f place;
    float heading;
};
GridPlace gridPlace(const TrackPath& path, int slot);

// Puts all riders on the grid, for the countdown.
void RR_raceGridSetup(Ride& ride);
// The countdown is over: everybody may ride.
void RR_raceStart(Ride& ride);
// The race has ended.
void RR_raceFinish(Ride& ride);
// Once a step, before the riders move: their order and places, the gaps between them, and who has finished.
void RR_raceTick(Ride& ride);
// Once a step, after they have moved: the clock, and whether the race is over.
void RR_racePost(Ride& ride);
bool RR_raceIsOver(const Ride& ride);
// Whoever is in World::riders but not yet in the race's order joins it. beginRaceStep() does it too.
void letNewRidersIn(Ride& ride);
