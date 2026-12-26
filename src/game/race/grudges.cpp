#include "game/race/grudges.hpp"

#include <algorithm>

#include "game/physics/ride.hpp"
#include "game/riders/cpu_attack.hpp"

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

// A rider of the computer who doesn't want to hit the other one would think about it again soon.
// But after a blow or an attack that goes into what they think about themselves, which nobody looks at: they hit back no
// sooner than usual.
void reactTo(const Ride& ride, Rider& victim, const Rider& attacker) {
    const RiderId id = attacker.machine.racer;
    if (victim.control == RiderControl::COMPUTER && !wantsToHit(victim.cpu, id)) {
        decisionOn(victim.cpu, victim.machine.racer).next_time = ride.world.race.time + fightStyleOf(ride.world, victim).react_delay;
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
    // Whoever doesn't want to hit the other one thinks about it again, if that is sooner.
    // As in reactTo, the times are mostly those of themselves, so it seldom happens.
    const float now = ride.world.race.time;
    for (Rider* const self : {&a, &b}) {
        const RiderId own = self->machine.racer;
        const RiderId other = (self == &a ? b : a).machine.racer;
        const float delay = fightStyleOf(ride.world, *self).react_delay;
        const CpuDecision* const decision = findDecision(self->cpu, own);
        if (self->control == RiderControl::COMPUTER && !wantsToHit(self->cpu, other) && decision != nullptr && decision->next_time - now > delay) {
            decisionOn(self->cpu, self == &a ? own : other).next_time = now + delay;
        }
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
    reactTo(ride, target, attacker);
    tauntLater(ride, attacker, target);
}

void RR_grudgeHit(Ride& ride, Rider& attacker, Rider& victim) {
    Deed& deed = deedAgainst(attacker, victim);
    deed.hit = deed.ever_hit = true;
    GangDeed& gang = attacker.deeds.gangs[victim.gang];
    gang.hit = gang.ever_hit = true;
    reactTo(ride, victim, attacker);
}

void RR_grudgeKnockout(Ride& ride, Rider& attacker, const Rider& victim) {
    Deed& deed = deedAgainst(attacker, victim);
    deed.knocked_out = true;
    deed.knockouts++;
    GangDeed& gang = attacker.deeds.gangs[victim.gang];
    gang.knocked_out = true;
    gang.knockouts++;
    // The two who are nearest think about the attacker again.
    const RiderId id = attacker.machine.racer;
    for (const RiderId near : {attacker.body.nearest, attacker.body.next_nearest}) {
        Rider* const other = ride.world.riders.find(near);
        if (other != nullptr && other->control == RiderControl::COMPUTER && !wantsToHit(other->cpu, id)) {
            decisionOn(other->cpu, id).next_time = ride.world.race.time + fightStyleOf(ride.world, *other).react_delay;
        }
    }
    attacker.cpu.win_taunt_time = ride.world.race.clock + 0.5f;
}
