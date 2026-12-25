// Whom the computer's riders are after, and when they strike. Later, with the attacks: RR_cpuAttack in the decomp's
// src/ai/fight.c. The driving already rides up to CpuState::targets.
#pragma once

#include "game/riders/cpu_rider.hpp"

// Once a step, after they have chosen their way and speed: chooses the targets and presses the buttons for it.
void RR_cpuAttack(CpuRider& self, RideButtons& held);
