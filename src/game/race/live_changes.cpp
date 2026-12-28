#include "game/race/live_changes.hpp"

#include <algorithm>
#include <utility>
#include <vector>

#include "game/core/numbers.hpp"
#include "game/people/spawn.hpp"
#include "game/race/police.hpp"
#include "game/race/spawn_plan.hpp"
#include "game/traffic/spawn.hpp"

namespace {

// How far the leading player is.
float leaderDist(const World& world) {
    const RaceState& race = world.race;
    const auto leader = static_cast<std::size_t>(race.leader);
    return race.leader >= 0 && leader < race.order.size() ? race.order[leader].dist : 0;
}

// Before the start there is nothing to change: the race makes its plans then.
void planAgain(World& world, SpawnPlan& plan, float per_km) {
    constexpr float SPREAD = 100;  // metres until the first one, at most
    const TrackKind* const track = world.content.tracks.find(world.track);
    if (world.race.phase != RacePhase::RACING || track == nullptr || !track->path) {
        return;
    }
    const float length = track->path->path_length;
    plan = spreadOver(length, static_cast<unsigned>(wholePart(length * 0.001f * per_km)), leaderDist(world), SPREAD, world.random);
}

// Police cars come among the other vehicles.
void planVehiclesAgain(World& world) {
    const RaceRules& rules = world.rules;
    world.race.police_car_share = policeCarShare(rules);
    planAgain(world, world.race.vehicle_plan, rules.vehicles_per_km + rules.police.per_km);
}

float withinLimits(float per_km) { return std::clamp(per_km, 0.0f, MAX_PER_KM); }

}  // namespace

void setTraffic(World& world, float per_km) {
    world.rules.vehicles_per_km = withinLimits(per_km);
    planVehiclesAgain(world);
}

void setPeople(World& world, float per_km) {
    world.rules.people_per_km = withinLimits(per_km);
    planAgain(world, world.race.people_plan, world.rules.people_per_km);
}

void setPolice(World& world, float per_km) {
    world.rules.police.per_km = withinLimits(per_km);
    planAgain(world, world.race.police_plan, world.rules.police.per_km);
    planVehiclesAgain(world);
}

void sendVehicle(Ride& ride, float ahead) {
    int police_cars = 0;
    const float share = std::exchange(ride.world.race.police_car_share, 0.0f);  // none of those
    RR_trafficSpawn(ride, leaderDist(ride.world) + ahead, police_cars);
    ride.world.race.police_car_share = share;
}

void sendPerson(Ride& ride, float ahead) { RR_propSpawn(ride, leaderDist(ride.world) + ahead); }

void sendPolice(Ride& ride, float ahead) { addPolice(ride, leaderDist(ride.world) + ahead); }

void clearVehicles(World& world) {
    std::vector<VehicleId> all;
    for (const auto [id, vehicle] : world.vehicles) {
        all.push_back(id);
    }
    for (const VehicleId id : all) {
        removeVehicle(world, id);
    }
}

void clearPeople(World& world) {
    std::vector<PersonId> all;
    for (const auto [id, person] : world.people) {
        all.push_back(id);
    }
    for (const PersonId id : all) {
        removePerson(world, id);
    }
}
