// Where the vehicles come from and where they go. From the decomp's src/race/race_setup.c and src/world/spawn.c.
//
// The race spreads them evenly over the track; each comes about 350 metres ahead of the leading player. Half of them
// drive along with the race, the others come the other way.
#pragma once

#include <optional>
#include <vector>

#include "game/physics/ride.hpp"
#include "game/traffic/vehicle.hpp"

constexpr float LANE_OFFSET = 2.75f;  // from the middle of the road to the middle of a lane

// At the start of a race: how many come and where. Takes a random number if any do.
void planTraffic(Ride& ride);
// Of all vehicles that come, how many are police cars that chase: 0 to 1.
float policeCarShare(const RaceRules& rules);
// Whose numbers the plan for the vehicles takes: RaceRules::has_planned_vehicles.
Random& vehicleRandom(World& world);
// Those that are due, by how far the leading player is.
void spawnTraffic(Ride& ride, float leader_dist);

// --- RaceRules::has_planned_vehicles ---

// Which vehicles still come depends on nothing else in the race.
struct VehiclePlan {
    SpawnPlan places;
    std::uint32_t seed = 0;
    float police_share = 0;
    bool operator==(const VehiclePlan&) const = default;
};
struct PlannedVehicle {
    VehiclePlan plan;            // the race's when it is the next one
    std::optional<Vehicle> car;  // as it will come, on the ground in its lane, but without its number. Nothing where none may stand
};
// The race's now. During the countdown the one that it will have if nobody changes the rules.
VehiclePlan vehiclePlan(const World& world, const TrackPath& path);
// All that still come, the next one first. When its time comes the race can still do without one, if there are too many or a free
// car is in its place.
std::vector<PlannedVehicle> plannedVehicles(const World& world, const TrackPath& path, const WorldMap& map);

// Takes those out of the race that are too far from every player. Of the original's traffic only what is on the part of the
// map around a camera drives.
void leaveFarTraffic(Ride& ride);

// The end of a vehicle. Nothing happens if it is gone already.
void removeVehicle(World& world, VehicleId id);

// One of the traffic of a free roam (race/roam.hpp): a free car that drives along the roads from there. Takes random numbers. None, if the
// world has no models.
VehicleId addRoamingVehicle(Ride& ride, const Vec3f& pos, const Vec2f& along);

// How many kinds addVehicle() knows by their numbers: first those of Content::vehicles, then those of Content::added_vehicles.
int vehicleKindCount(const Content& content);
// One more, that far along the track, which stays there (Vehicle::is_kept). `dir` is 1 with the race and -1 against it. None, if the track has no path or there is no such model.
VehicleId addVehicle(World& world, const TrackPath& path, int model, float dist, float dir);
// The same for one that stands anywhere in the world (game/cars/free_cars.hpp). `heading` in radians.
VehicleId addVehicleAt(World& world, int model, const Vec3f& pos, float heading);

// --- Parts of it ---

struct TrackSpot {
    int node = 0;
    float t = 0;
};
// The place that far along the track, or nothing where things mustn't be put: at junctions and some other places.
std::optional<TrackSpot> RR_roadSpotFind(const TrackPath& path, float dist);
// Into its lane there, driving along Vehicle::dir as one of the traffic.
void placeOnPath(Vehicle& car, const TrackPath& path, const TrackSpot& spot, float gravity);
// `police_cars` counts them, for the limit of PoliceRules::most_cars.
void RR_trafficSpawn(Ride& ride, float dist, int& police_cars);
// A new one, not on the road yet. `is_police` is one that chases. Takes random numbers.
Vehicle RR_trafficInit(Ride& ride, int number, bool is_police);
// Puts it on the road there. By chance it comes the other way, but police cars never do.
void RR_trafficPlace(Ride& ride, Vehicle& car, const TrackSpot& spot);
