// Mods' scripts beside a race. Whoever decides the race runs them after each step: the host of an online one, and the PC itself
// if nobody else is in it. Both do it here, so a mod finds the same race in both.
//
//     script_steps.raceBegins();                                  // the riders are there
//     stepRace(world, map, inputs, events);                       // each step
//     script_steps.run(scripts, world, map.zones, events);
//     if (hasRaceRequest(world)) ...                              // a script wants another race, or none
//     tidyWorld(world);                                           // before the next step
#pragma once

#include <span>
#include <vector>

#include "game/cars/vehicle_hits.hpp"
#include "game/physics/ride.hpp"
#include "game/race/police_watch.hpp"
#include "game/things/object_hits.hpp"
#include "game/world.hpp"
#include "game/zones.hpp"
#include "mods/race_scripts.hpp"

class ScriptSteps {
public:
    void raceBegins() { m_is_new_race = true; }
    // `events`: what has happened in the step.
    void run(RaceScripts& scripts, World& world, const std::vector<Zone>& zones, std::span<const RideEvent> events);

private:
    bool m_is_new_race = false;  // the scripts haven't heard of it yet
    ZoneWatch m_zones;
    PoliceWatch m_police;
    VehicleHits m_vehicle_hits;
    ObjectHits m_object_hits;
};

// Whether world.request can be fulfilled. One for a track that isn't there is taken back.
bool hasRaceRequest(World& world);

// Scripts and the console can write anything into the World. What would break the race, or what the players' PCs would refuse, is
// put right here.
void tidyWorld(World& world);
