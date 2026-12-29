// Each rider's place on the track. From the decomp's src/ai/route.c, cpu.c, path.c and track_roads.c.
#pragma once

#include "game/physics/ride.hpp"
#include "game/race/standing.hpp"
#include "game/race/track_path.hpp"

// --- A place on the path, counted along its nodes ---

// Back to the start of the path. Who he is and whether he is still in the race stay.
void RR_racerInfoReset(const TrackPath& path, RacerInfo& info);
// The place that is `dist` away from the start of his node, no further than the ends of the path. Of one who
// has finished it is his own place.
void RR_racerInfoPlaceAt(const TrackPath& path, float dist, const RacerInfo& info, int& node, float& t);
// Moves him there, forwards or back, and gives the way between.
float RR_racerInfoMove(const TrackPath& path, RacerInfo& info, int node, float t);
// The same only forwards: in a circuit over the start if need be, elsewhere a place further back gives 0.
float RR_racerInfoAdvance(const TrackPath& path, RacerInfo& info, int node, float t);
// How far he got in the race, laps included; 0 if he is out. Counts the lap when he passes the finish.
float RR_racerInfoDist(const Ride& ride, Rider& rider);

// --- Every step ---

// Finds a player's place on the path. Not after he has finished. A rider of the computer does it in RR_cpuDrive.
void RR_racerFollowPath(Ride& ride, Rider& rider);
// Moves his place in the race to where he is. False if he can't be found on the track.
bool RR_racerTrackUpdate(Ride& ride, Rider& rider);
// The second half of that: whether he is off the track, and what he skipped there. `moved`: how far he got along the track in this step.
void noteSkipped(Ride& ride, Rider& rider, float moved, bool was_off_path);
// Whoever is off the path is looked for every so many steps, each rider in a step of his own.
// Then: one who has lost the path is on it again if it is found where they are.
void findPathAgain(Ride& ride, Rider& rider);
bool searchesNow(const World& world, RiderId id);
// Notes when he lost the path.
void RR_racerLeavePath(const World& world, Rider& rider);
// Looks for the nearest node again, from his last one on; -1 if there is none near by or he faces the other way.
int RR_racerFindNode(const Ride& ride, Rider& rider);

// --- His place beside the path ---

// For the grid, and once he was put elsewhere.
void RR_racerPathInit(const Ride& ride, Rider& rider);
void RR_racerPathReset(Rider& rider);

// --- The arrow that shows him the way ---

void RR_racerWayBack(const Ride& ride, Rider& rider);
void RR_racerWayAhead(const Ride& ride, Rider& rider);

struct RacerArrow {
    enum class Reason : std::uint8_t { TURN, OFF_TRACK, OFF_PATH };
    TurnKind kind = TurnKind::NONE;
    Reason reason = Reason::TURN;  // the original colours it by this; for a turn it blinks twice a second
};
RacerArrow RR_racerArrow(const TrackPath& path, const World& world, const Rider& rider);

// Where he is in the list of all riders, and how far he got.
inline TrackPos& trackPosOf(World& world, const Rider& rider) { return world.race.order[static_cast<std::size_t>(rider.order)]; }
inline const TrackPos& trackPosOf(const World& world, const Rider& rider) { return world.race.order[static_cast<std::size_t>(rider.order)]; }
// The one farthest ahead, the police too, as in the original. But not those whom a mod has patrol, wait or chase: the others
// don't ride by them. Null if there is nobody else.
const TrackPos* firstInOrder(const World& world);
