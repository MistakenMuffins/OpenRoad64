// The ready-made things that a mod can have a rider of the computer do instead of racing: RideTask in orders.hpp.
#pragma once

#include <optional>

#include "game/riders/cpu_rider.hpp"

// The controls for this step, before RR_cpuAttack presses its buttons. Nothing: this task leaves the driving to planRide().
std::optional<RideControls> planTask(CpuRider& self);
