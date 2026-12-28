// Changes to a race that is already running, where a new rule alone isn't enough: what comes along the road is planned at
// its start. For whoever runs the race, between two steps. They take random numbers of the race.
#pragma once

#include "game/physics/ride.hpp"
#include "game/race/spawn_plan.hpp"

// How many come along the road from now on, for each kilometre. Those who are there already stay.
void setTraffic(World& world, float per_km);
void setPeople(World& world, float per_km);
void setPolice(World& world, float per_km);

// All that PoliceRules has, by its names for scripts: from 0 to `most`.
template <typename T>
struct PoliceRule {
    const char* name;
    T PoliceRules::*member;
    T most;
};
inline constexpr PoliceRule<int> POLICE_COUNTS[] = {{"most_riders", &PoliceRules::most_riders, MOST_POLICE_RIDERS}, {"most_cars", &PoliceRules::most_cars, static_cast<int>(MAX_ON_ROAD)}};
inline constexpr PoliceRule<float> POLICE_NUMBERS[] = {
    {"per_km", &PoliceRules::per_km, MAX_PER_KM},           {"ahead", &PoliceRules::ahead, 100000},
    {"back_after", &PoliceRules::back_after, 100000},       {"chase_seconds", &PoliceRules::chase_seconds, 100000},
    {"car_share", &PoliceRules::car_share, 1000},           {"car_chase_seconds", &PoliceRules::car_chase_seconds, 100000},
    {"car_speed", &PoliceRules::car_speed, 1000}};
// Sets them all, within these limits. With more riders than there are new ones belong to the race at once; with fewer, some of those
// who aren't out leave it.
void setPoliceRules(World& world, const PoliceRules& rules);

// One comes to the road now, `ahead` metres before the leading player. Nothing happens where there is no place for it.
void sendVehicle(Ride& ride, float ahead);
void sendPerson(Ride& ride, float ahead);
void sendPolice(Ride& ride, float ahead);

void clearVehicles(World& world);
void clearPeople(World& world);
