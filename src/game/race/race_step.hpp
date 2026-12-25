// A whole race, step by step. From the assets of the ROM to a race that rides:
//
//     World world;
//     world.content = raceContent(assets);          // race_content.hpp; once, and then copied for each race
//     world.rules.level = RaceLevel::LEVEL_1;       // rules, bugs and random.seed as one likes, before startRace
//     startRace(world, track, riders);              // they come onto the grid in the first step
//
//     // Every world.rules.stepSeconds():
//     inputs[player_id.index] = ...;                // whoever has no input there does nothing
//     events.clear();
//     stepRace(world, assets.world, inputs, events);
//
// The countdown runs by itself (countdownSign() in race.hpp), and so does the end: RaceState::phase. Riders may be added
// with addRider() or removed from World::riders between any two steps.
//
// The computer's riders have no mind of their own yet: they do what `inputs` says for them too. Until RR_cpuDrive is
// translated, roadInput() can ride for them.
#pragma once

#include <span>
#include <string>
#include <vector>

#include "assets/world_map.hpp"
#include "game/physics/bike_controls.hpp"
#include "game/physics/ride.hpp"

struct NewRider {
    std::string name;
    TextId bike;
    RiderControl control = RiderControl::COMPUTER;
    RiderFigure figure = {};
};

// Starts a race on that track with these riders, whose IDs are 0, 1, 2 ... in this order. False, and no race, if the
// track or a bike doesn't exist.
bool startRace(World& world, const TextId& track, std::span<const NewRider> riders);

// Moves the whole race one step. `inputs` is by slot. Holds the ConsoleFloats itself.
void stepRace(World& world, const WorldMap& map, std::span<const RiderInput> inputs, std::vector<RideEvent>& events);

// STANDS IN for the computer's riders: full throttle along the road, `offset` metres to the right of its middle, and
// slower before bends that are too tight.
RiderInput roadInput(const World& world, const Rider& rider, float offset);
// What a rider of the computer does until then: that, each in a lane of his own. Only from what is in the World, so every
// PC gets the same.
RiderInput computerInput(const World& world, const Rider& rider);

// The same for a race online, in which the computer's riders need no input: every PC works it out itself.
void stepOnline(World& world, const WorldMap& map, std::span<const RiderInput> players, std::vector<RideEvent>& events);

// --- The parts of a step, in this order ---

// beginRaceStep(ride);                             // race.hpp
void collideAndPush(Ride& ride);                    // collisions, the help for those behind, and all forces
void driveRider(Ride& ride, Rider& rider, const RiderInput& input);  // each active one: his place and his controls
void applyControls(Ride& ride, Rider& rider, RideControls controls);  // the second half of that
void moveRiders(Ride& ride);                        // bikes and riders move, and some are put back on the road
void countDazes(Ride& ride);                        // the end of moveRiders: how long they have been stunned or blinded
// endRaceStep(ride);
