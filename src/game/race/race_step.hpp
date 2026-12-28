// A whole race, step by step. From the assets of the ROM to a race that rides:
//
//     World world;
//     world.content = raceContent(assets);          // race_content.hpp; once, and then copied for each race
//     world.rules.level = RaceLevel::LEVEL_1;       // rules, bugs and random.seed as one likes, before startRace
//     startRace(world, track, riders);              // they come onto the grid in the first step
//
//     // Every world.rules.stepSeconds():
//     inputs[player_id.index] = ...;                // a player who has no input there does nothing
//     events.clear();
//     stepRace(world, assets.world, inputs, events);
//
// The countdown runs by itself (countdownSign() in race.hpp), and so does the end: RaceState::phase. Riders may be added
// with addRider() or removed from World::riders between any two steps.
//
// The computer's riders need no input: every PC works out the same from the World. addComputerRiders() in
// riders/pick.hpp adds the original's.
#pragma once

#include <span>
#include <string>
#include <vector>

#include "assets/world_map.hpp"
#include "game/physics/ride.hpp"

struct NewRider {
    std::string name;
    TextId bike;
    RiderControl control = RiderControl::COMPUTER;
    RiderFigure figure = {};
    RiderCharacter character = {};
};

// Starts a race on that track with these riders, whose IDs are 0, 1, 2 ... in this order. False, and no race, if the
// track or a bike doesn't exist.
bool startRace(World& world, const TextId& track, std::span<const NewRider> riders);

// Moves the whole race one step. `inputs` is by slot. Holds the ConsoleFloats itself.
void stepRace(World& world, const WorldMap& map, std::span<const RiderInput> inputs, std::vector<RideEvent>& events);

// --- The parts of a step, in this order, after the sun has moved ---

// beginRaceStep(ride);                             // race.hpp
void collideAndPush(Ride& ride);                    // collisions, the help for those behind, and all forces
void driveRider(Ride& ride, Rider& rider, const RiderInput& input);  // each active one: his place and his controls
void moveRiders(Ride& ride);                        // bikes and riders move, and some are put back on the road
void countDazes(Ride& ride);                        // the end of moveRiders: how long they have been stunned or blinded
// movePeople(ride);                                // people/people.hpp: those on foot
// leaveFarPeople(ride);                            // people/spawn.hpp
// moveTraffic(ride);                               // traffic/traffic.hpp: the vehicles
// leaveFarTraffic(ride);                           // traffic/spawn.hpp
// stepPolice(ride);                                // police.hpp
// endRaceStep(ride);
