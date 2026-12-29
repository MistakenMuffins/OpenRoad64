#include "game/race/live_changes.hpp"

#include <algorithm>
#include <utility>
#include <vector>

#include "game/core/numbers.hpp"
#include "game/people/spawn.hpp"
#include "game/race/police.hpp"
#include "game/race/spawn_plan.hpp"
#include "game/riders/pick.hpp"
#include "game/traffic/spawn.hpp"

namespace {

// How far the leading player is.
float leaderDist(const World& world) {
    const RaceState& race = world.race;
    const auto leader = static_cast<std::size_t>(race.leader);
    return race.leader >= 0 && leader < race.order.size() ? race.order[leader].dist : 0;
}

// Before the start there is nothing to change: the race makes its plans then.
void planAgain(World& world, SpawnPlan& plan, float per_km, Random& random) {
    constexpr float SPREAD = 100;  // metres until the first one, at most
    const TrackKind* const track = world.content.tracks.find(world.track);
    if (world.race.phase != RacePhase::RACING || track == nullptr || !track->path) {
        return;
    }
    const float length = track->path->path_length;
    plan = spreadOver(length, static_cast<unsigned>(wholePart(length * 0.001f * per_km)), leaderDist(world), SPREAD, random);
}

// Police cars come among the other vehicles.
void planVehiclesAgain(World& world) {
    const RaceRules& rules = world.rules;
    world.race.police_car_share = policeCarShare(rules);
    planAgain(world, world.race.vehicle_plan, rules.vehicles_per_km + rules.police.per_km, vehicleRandom(world));
}

float withinLimits(float per_km) { return std::clamp(per_km, 0.0f, MAX_PER_KM); }

}  // namespace

void setTraffic(World& world, float per_km) {
    world.rules.vehicles_per_km = withinLimits(per_km);
    planVehiclesAgain(world);
}

void setPeople(World& world, float per_km) {
    world.rules.people_per_km = withinLimits(per_km);
    planAgain(world, world.race.people_plan, world.rules.people_per_km, world.random);
}

void setPolice(World& world, float per_km) {
    world.rules.police.per_km = withinLimits(per_km);
    planAgain(world, world.race.police_plan, world.rules.police.per_km, world.random);
    planVehiclesAgain(world);
}

void setPoliceRules(World& world, const PoliceRules& rules) {
    const PoliceRules before = world.rules.police;
    PoliceRules& now = world.rules.police;
    for (const auto& [name, member, most] : POLICE_COUNTS) {
        now.*member = std::clamp(rules.*member, 0, most);
    }
    for (const auto& [name, member, most] : POLICE_NUMBERS) {
        now.*member = std::clamp(rules.*member, 0.0f, most);
    }
    int count = 0;  // also of those who were out when there were to be fewer, and stayed
    for (const auto [id, rider] : world.riders) {
        count += isComputersPolice(rider) ? 1 : 0;
    }
    for (int i = std::max(before.most_riders, count); i < now.most_riders; i++) {
        addPoliceRider(world);
    }
    std::vector<RiderId> leaving;
    for (const auto [id, rider] : world.riders) {
        const bool is_waiting_for_call = rider.info.is_cop && !isSomebodys(rider) && !rider.is_active && !rider.police.is_called;
        if (is_waiting_for_call && static_cast<int>(leaving.size()) < before.most_riders - now.most_riders) {
            leaving.push_back(id);
        }
    }
    for (const RiderId id : leaving) {
        world.riders.remove(id);
    }
    if (now.per_km != before.per_km) {
        setPolice(world, now.per_km);
    } else if (now.car_share != before.car_share) {
        planVehiclesAgain(world);
    }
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
