// Where the vehicles come from and where they go. From the decomp's src/race/race_setup.c and src/world/spawn.c.
//
// The race spreads them evenly over the track; each comes about 350 metres ahead of the leading player. Half of them
// drive along with the race, the others come the other way.
#pragma once

#include <optional>

#include "game/physics/ride.hpp"

// At the start of a race: how many come and where. Takes a random number if any do.
void planTraffic(Ride& ride);
// Those that are due, by how far the leading player is.
void spawnTraffic(Ride& ride, float leader_dist);
// Takes those out of the race that are too far from every player. Of the original's traffic only what is on the part of the
// map around a camera drives.
void leaveFarTraffic(Ride& ride);

// The end of a vehicle. Nothing happens if it is gone already.
void removeVehicle(World& world, VehicleId id);

// One more, that far along the track, which stays there (Vehicle::is_kept): for tests. `dir` is 1 with the race and -1 against it. Nobody, if the track has no
// path or there is no such model.
VehicleId addVehicle(World& world, const TrackPath& path, int model, float dist, float dir);

// No limit of the game's design. It stops a bad packet from filling the memory.
constexpr std::uint32_t MAX_VEHICLES = 10000;
constexpr float MAX_PER_KM = 1000;

// --- Parts of it ---

struct RoadSpot {
    int node = 0;
    float t = 0;
};
// The place that far along the track, or nothing where things mustn't be put: at junctions and some other places.
std::optional<RoadSpot> RR_roadSpotFind(const TrackPath& path, float dist);
// `police_cars` counts them, for the limit of three.
void RR_trafficSpawn(Ride& ride, float dist, int& police_cars);
// A new one, not on the road yet. `is_police` is one that chases. Takes random numbers.
Vehicle RR_trafficInit(Ride& ride, int number, bool is_police);
// Puts it on the road there. By chance it comes the other way, but police cars never do.
void RR_trafficPlace(Ride& ride, Vehicle& car, const RoadSpot& spot);
