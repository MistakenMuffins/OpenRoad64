// Putting riders back on the road, and helping those who fall behind. From the decomp's src/ai/route.c and
// draft.c and src/physics/bike.c.
#pragma once

#include "game/physics/ride.hpp"

// Once a step for each rider, after his bike has moved: lets him sink in deep water, and puts him back on the
// road if he has crashed or is lost. If his bike is beyond repair he is out of the race instead.
void RR_racerCheckRespawn(Ride& ride, Rider& rider);

// Puts a rider back on the road, `dist` ahead of where he left it, on a new bike with the old one's health.
// Not past others or the finish, nor at a junction; at least `range` ahead. `keep`: past others too. False if it
// isn't possible now: only one rider a step can be put back (RaceState::can_put_back).
bool RR_racerPutBack(Ride& ride, Rider& rider, float dist, float range, bool keep);
// How far ahead somebody who has crashed is put back: some of the way that he has missed.
float RR_racerPutBackDist(const Ride& ride, const Rider& rider);
// And how fast he is then: the further back in the race, the faster.
float RR_racerPutBackSpeed(const World& world, const Rider& rider);

// Brings a player who has fallen far behind back to the others, at the cost of some of his bike's health. The
// original does it once a step for each player in races of two and more, before the forces.
// Only if RaceRules::catches_up.
void RR_racerCatchUp(Ride& ride, Rider& rider);

// Once a step for each rider, before the forces: whoever is behind rides faster and holds the road better, and who is
// ahead the other way round.
void RR_racerRubberBand(const Ride& ride, Rider& rider);
