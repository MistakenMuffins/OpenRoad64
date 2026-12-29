// From what a rider holds down to what his bike does. From the decomp's src/physics/bike.c.
//
//     RideControls controls = RR_racerPlayerControls(rider, input);  // a computer rider makes his own
//     applyControls(ride, rider, controls);
#pragma once

#include "game/physics/ride.hpp"

struct RideControls {
    RideButtons held;
    RideButtons changed;  // pressed or let go since the last step
    float throttle = 0;   // the speed that the engine should have, in turns a minute
    float turn = 0;       // of the front wheel, in radians
    Vec3f steer;          // x is how far to lean; y and z are pitch and heading in the air
};

// What a player's input means for his bike now. Notes the buttons for the next step.
RideControls RR_racerPlayerControls(Rider& rider, const RiderInput& input);

// Through the filter to the bike. Nothing but the throttle while he is dazed.
void applyControls(Ride& ride, Rider& rider, RideControls controls);

// --- Rider::controls_filter ---

// Changes the controls as the rider's filter says.
void filterControls(const Ride& ride, Rider& rider, RideControls& controls);

// NO_CONTROLS: only the brake is held. For a player who is a cop, at the end of the race.
void RR_racerNoControls(RideControls& controls);
// AT_START: only weapons, and the engine can be revved. RR_cpuWaitControls is what the computer's riders do.
void RR_racerControlsAtStart(RideControls& controls);
// ROLL_OUT: after the finish the bike rolls to a stop.
void RR_racerControlsRollOut(RideControls& controls);
// Whether one of the police who waits by the road may ride now. Who waits by a mod's word stays.
bool hasLeaderPassed(const World& world, const Rider& rider);
// WAIT_FOR_LEADER: a cop who waits by the road with his engine off, until the first one has passed him.
void RR_racerControlsWaitForLeader(Rider& rider, RideControls& controls, bool has_leader_passed);

// Not a filter: everything is let go but the throttle, while a rider is dazed.
void RR_racerControlsRelease(Rider& rider, RideControls& controls);

// --- The bike ---

// Between RR_bikeForces and RR_bikeUpdate: throttle, gears, brake and wheelie, and the springs that lean the bike or
// turn it in the air.
void RR_bikeApplyControls(Ride& ride, Rider& rider, const RideControls& controls);
// The automatic gears.
void RR_bikeAutoShift(Bike& bike);
