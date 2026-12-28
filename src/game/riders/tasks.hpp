// The ready-made things that a mod can have a rider of the computer do instead of racing: RideTask in orders.hpp. How they ride for it
// is in way_drive.hpp and way_turn.hpp. The original's planRide() takes over as soon as they only have the race to ride again, and while
// whom they chase or want to overtake is far ahead.
#pragma once

#include <optional>

#include "game/riders/cpu_rider.hpp"

// The controls for this step, before RR_cpuAttack presses its buttons. Nothing: planRide() drives.
std::optional<RideControls> planTask(CpuRider& self);

// What scripts are told. Metres; for a distance of 0 what is usual for the task.
float usualDistance(RideTask task, float distance);
