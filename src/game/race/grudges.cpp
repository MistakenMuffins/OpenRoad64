#include "game/race/grudges.hpp"

#include <algorithm>

#include "game/physics/ride.hpp"
#include "game/riders/cpu_rider.hpp"

// Later, with the computer's riders: each of these also makes those concerned decide sooner about hitting back
// (CpuState::decide_time), and a knockout brings on a taunt (win_taunt_time). ORIGINAL BUGS there:
// RR_grudgeBump, RR_grudgeAttack and RR_grudgeHit set the wrong entry of decide_time, see the decomp.

namespace {

Deed& deedAgainst(Rider& doer, const Rider& victim) {
    std::vector<Deed>& deeds = doer.deeds.riders;
    const RiderId id = victim.machine.racer;
    const auto found = std::ranges::find(deeds, id, &Deed::victim);
    return found != deeds.end() ? *found : deeds.emplace_back(Deed{.victim = id});
}

void tauntLater(const Ride& ride, Rider& a, Rider& b) {
    for (Rider* rider : {&a, &b}) {
        rider->cpu.taunt_time = ride.world.race.clock + fightStyleOf(ride.world, *rider).taunt_delay;
    }
}

}  // namespace

const Deed* findDeed(const Deeds& deeds, RiderId victim) {
    const auto found = std::ranges::find(deeds.riders, victim, &Deed::victim);
    return found != deeds.riders.end() ? &*found : nullptr;
}

void forgetLately(Deeds& deeds) {
    for (Deed& deed : deeds.riders) {
        deed.bumped = deed.attacked = deed.hit = deed.knocked_out = false;
    }
    for (GangDeed& deed : deeds.gangs) {
        deed.attacked = deed.hit = deed.knocked_out = false;
    }
}

void RR_grudgeBump(Ride& ride, Rider& a, Rider& b) {
    for (Deed* const deed : {&deedAgainst(a, b), &deedAgainst(b, a)}) {
        deed->bumped = deed->ever_bumped = true;
    }
    tauntLater(ride, a, b);
}

void RR_grudgeAttack(Ride& ride, Rider& attacker, Rider& target) {
    constexpr float NEAR_SQ = 5;
    if (RR_vec3DistanceSq(attacker.machine.body.pos, target.machine.body.pos) > NEAR_SQ) {
        return;
    }
    Deed& deed = deedAgainst(attacker, target);
    deed.attacked = deed.ever_attacked = true;
    GangDeed& gang = attacker.deeds.gangs[target.gang];
    gang.attacked = gang.ever_attacked = true;
    tauntLater(ride, attacker, target);
}

void RR_grudgeHit(Rider& attacker, const Rider& victim) {
    Deed& deed = deedAgainst(attacker, victim);
    deed.hit = deed.ever_hit = true;
    GangDeed& gang = attacker.deeds.gangs[victim.gang];
    gang.hit = gang.ever_hit = true;
}

void RR_grudgeKnockout(Rider& attacker, const Rider& victim) {
    Deed& deed = deedAgainst(attacker, victim);
    deed.knocked_out = true;
    deed.knockouts++;
    GangDeed& gang = attacker.deeds.gangs[victim.gang];
    gang.knocked_out = true;
    gang.knockouts++;
}
