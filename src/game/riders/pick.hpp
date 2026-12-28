// Who of the computer's riders takes part in a race. From RR_cpuPickRiders in the decomp's src/ai/cpu.c, and what its
// src/race/race_setup.c and src/menu/frontend.c ask it for.
#pragma once

#include <array>

#include "game/world.hpp"

// How many each gang gets, the players included, in the order of RiderTables::gang_order for the first player's gang.
using RiderGroups = std::array<int, RiderTables::GROUP_COUNT>;

// Adds World::rules.computer_riders behind the players, each with a name, a bike, clothes and a character for the
// race's level. Call it after startRace() and before the first step. Takes random numbers from the World.
// Also the police, PoliceRules::most_riders of them, who come during the race.
// `groups`: how many each gang gets instead, the players included; the players stay in the gangs that they are in.
void addComputerRiders(World& world, const RiderGroups* groups = nullptr);
// One more, who isn't out yet: for addPolice() in race/police.hpp. Nobody, if the race's level has none. Takes no random numbers.
RiderId addPoliceRider(World& world);
// The same with one of the profiles, which needn't be one of the police's. Nobody, if there is no such one.
RiderId addPoliceRider(World& world, const TextId& profile);
// One more who races, also during the race. Nobody, if the race's level has none. Takes no random numbers.
RiderId addComputerRacer(World& world);

// --- As the original asks for them ---

struct RiderPick {
    RiderGroups counts{};
    RaceLevel level = RaceLevel::LEVEL_1;
    // From 0 to 1. The first few get one skill, and those after them less and less from skill_max to skill_min.
    float skill_min = 0;
    float skill_max = 1;
    float first_skill = 1;
    int first_count = 2;
};
// The profiles' names and which of their two names each gets. `players` are the gangs of the players.
struct PickedRider {
    TextId profile;
    int name = 0;
};
std::vector<PickedRider> RR_cpuPickRiders(const RiderTables& tables, const RiderPick& pick, const std::vector<Gang>& players, Random& random);

// Who somebody with that profile is.
RiderCharacter characterOf(const TextId& id, const RiderProfile& profile);

// The clothes of somebody who would like to have these: others of the same kind if a player wears them already.
int RR_skinPickUnused(const World& world, int skin);
