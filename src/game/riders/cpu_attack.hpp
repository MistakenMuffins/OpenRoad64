// The computer's riders in a fight: whom they are after, whether they want to hit them, and when they strike. From the
// decomp's src/ai/fight.c; what they are like is in FightStyle.
//
// They look at two others: the main target, which is the first in the race, and the nearest rider. For each they decide
// now and then whether they want to hit them: by chance, by both gangs and by what that one did before (grudges.hpp).
// The driving (lane.hpp) then rides up to them.
#pragma once

#include "game/riders/cpu_rider.hpp"

// Null if they haven't thought about that one yet.
const CpuDecision* findDecision(const CpuState& cpu, RiderId other);
CpuDecision& decisionOn(CpuState& cpu, RiderId other);
bool wantsToHit(const CpuState& cpu, RiderId other);
// The two, each null if they don't want to hit that one. With a mod's order it is only the one that this names, as the main one.
struct WantedRiders {
    const Rider* main;
    const Rider* near;
};
WantedRiders wantedBy(const CpuRider& self);
WantedRiders ownWantedBy(const CpuRider& self);  // whatever a mod says
// Whom they have decided to hit themselves, whatever a mod says: of two the nearer one. Nobody if they want to hit neither.
RiderId ownTargetOf(const World& world, const Rider& rider);

// Once a step, after they have chosen their way and speed: presses the buttons for it.
void RR_cpuAttack(CpuRider& self, RideButtons& held);

// The parts of it. When they may strike again.
void waitForNextAttack(CpuRider& self);
// Which side to hit on: 1 left, -1 right.
float RR_attackSide(CpuRider& self);
// Where such a blow would land now.
Vec3f RR_attackPoint(CpuRider& self, AttackMove move);
// Where a point that moves with their bike will be.
Vec3f RR_racerPredictPoint(const Rider& rider, const Vec3f& point, float seconds);
RiderId RR_cpuMainTarget(const CpuRider& self);
// They may taunt when it is time, and after they have knocked somebody out.
void RR_cpuTaunt(CpuRider& self, RideButtons& held);
void RR_cpuWinTaunt(CpuRider& self, RideButtons& held);
