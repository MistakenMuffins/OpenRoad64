// A rider of the computer: getting them ready, and what their styles say. From the decomp's src/ai/cpu.c.
//
// How they ride is in cpu_drive.hpp (what they do in a step), lane.hpp (where on the road) and pace.hpp (how fast). Whom
// they attack is in cpu_attack.hpp.
#pragma once

#include "game/physics/bike_controls.hpp"
#include "game/physics/ride.hpp"
#include "game/race/racer_info.hpp"

// One of them in one step, with all that the driving asks for again and again.
struct CpuRider {
    Ride& ride;
    Rider& rider;
    CpuState& cpu;
    const DriveStyle& drive;
    const FightStyle& fight;
    const PaceStyle& pace;
    float most_speed = 0;  // that their task needs in this step, in metres a second. 0: no such limit

    CpuRider(Ride& in_ride, Rider& who);

    // How far they got, laps included.
    float dist() const { return trackPosOf(ride.world, rider).dist; }
    // Null if there is no such rider any more.
    const Rider* find(RiderId id) const { return static_cast<const World&>(ride.world).riders.find(id); }
};

// The profile of a rider, or PLAYER_PROFILE's; without that one, too, neutral values.
const RiderProfile& profileOf(const World& world, const Rider& rider);
const DriveStyle& driveStyleOf(const World& world, const Rider& rider);
const FightStyle& fightStyleOf(const World& world, const Rider& rider);
const PaceStyle& paceStyleOf(const World& world, const Rider& rider);

// On the grid, after RR_racerPathInit. Takes three random numbers.
void RR_cpuInit(CpuRider& self);
// Forgets whom they are after and gives their tires more grip than a player's: also when they are put back on the road.
// Takes a random number.
void RR_cpuReset(CpuRider& self);

// Another place on the road for the next 15 to 25 seconds. Takes two random numbers.
void chooseCruiseOffset(CpuRider& self);

// The original has nothing like these: the computer begins to ride for somebody during the race, such as a player whose
// connection is gone, or stops doing it.
void takeOver(CpuRider& self);
void giveBack(Ride& ride, Rider& rider);
// After a mod has changed RiderValues::grip: the tires as whoever rides now gets them.
void refreshGrip(const World& world, Rider& rider);

// ControlsFilter::AT_START for them: they stand on the brake, and in level 1 they rev along with the players.
void RR_cpuWaitControls(const World& world, const Rider& rider, RideControls& controls);
