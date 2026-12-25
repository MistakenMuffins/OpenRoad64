// STANDS IN for the original's physics and computer riders until they are ported: a straight road,
// simple bikes, simple hits. The networking uses only these functions, so the real ones can take
// their place without changes there. They must keep two promises: the same input gives the same
// result on every PC, and stepMotion() changes nothing but the motion it is given.
#pragma once

#include <span>
#include <vector>

#include "game/world.hpp"

// Its own pace, whatever RaceRules::steps_per_second says.
constexpr int STEPS_PER_SECOND = 60;
constexpr float STEP_SECONDS = 1.0f / STEPS_PER_SECOND;

constexpr float ROAD_HALF_WIDTH = 8.0f;
constexpr float BIKE_LENGTH = 2.2f;
constexpr float BIKE_WIDTH = 0.8f;

// One step of one rider, without contact. Clients run it for their own riders ahead of the host,
// and again when the host corrects them. True if this step starts an attack.
bool stepMotion(const World& world, const Rider& rider, RiderMotion& motion, const RiderInput& input);

// How far one bike is pushed sideways out of another. Of two bikes in the very same place, the
// "first" goes right. Work out all pushes before applying any, so that the order can't matter.
float contactPush(const RiderMotion& bike, const RiderMotion& other, bool bike_is_first);
void applyPush(RiderMotion& motion, float push);

// Moves everyone one step, settles contact, places and who has finished. `inputs` is by slot.
// Returns those who started an attack.
std::vector<RiderId> stepRiders(World& world, std::span<const RiderInput> inputs);

// Where a rider will be if it goes on like this for some steps.
RiderMotion moveAhead(RiderMotion motion, float steps);

// `slack` is in metres, for doubts about where exactly somebody was.
bool canReach(const RiderMotion& attacker, const RiderMotion& target, float slack);
// Starts an attack even if the rider was hit a moment ago.
void startAttack(RiderMotion& motion);
void landAttack(World& world, RiderId attacker, RiderId victim);

RiderInput computerInput(World& world, RiderId id);

// Puts somebody who comes in the middle of a race beside the last one still racing.
void placeLateRider(World& world, RiderId id);
