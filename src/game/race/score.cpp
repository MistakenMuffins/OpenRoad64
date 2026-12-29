#include "game/race/score.hpp"

#include "game/core/numbers.hpp"
#include "game/race/rules.hpp"

void passTag(Ride& ride, Rider& from, Rider& to) {
    from.info.is_it = false;
    to.info.is_it = true;
    ride.send({.kind = RideEventKind::TAGGED, .rider = to.machine.racer, .other = from.machine.racer, .place = to.body.body.pos});
}

namespace {

// The original has the same lines twice. And no police in a game of tag: here they never get the tag, as they aren't in the race.
void scoreDowned(Ride& ride, Rider& hitter, Rider& victim) {
    World& world = ride.world;
    if (world.race.is_over || &hitter == &victim || hitter.is_beside_race) {
        return;
    }
    const ModeRules& mode = modeRules(world);
    if (mode.scores_downs) {
        hitter.score++;
    }
    if (mode.player_is_cop && hitter.info.is_cop && hitter.control == RiderControl::PLAYER && victim.info.racing) {
        hitter.score++;
        bustRider(ride, victim, hitter);
    }
    if (mode.is_tag) {
        if (victim.info.is_it) {
            hitter.score++;
        } else if (hitter.info.is_it && !victim.info.is_cop && !victim.is_beside_race) {
            passTag(ride, hitter, victim);
        }
    }
}

}  // namespace

void RR_scoreKnockout(Ride& ride, Rider& hitter, Rider& victim) { scoreDowned(ride, hitter, victim); }
void RR_scoreCrash(Ride& ride, Rider& hitter, Rider& victim) { scoreDowned(ride, hitter, victim); }

void RR_scorePedHit(const Ride& ride, Rider& hitter) {
    if (!ride.world.race.is_over && modeRules(ride.world).scores_people && !hitter.is_beside_race) {
        hitter.score++;
    }
}

void RR_tagPass(Ride& ride, Rider& from, Rider& to) {
    if (!ride.world.race.is_over && modeRules(ride.world).is_tag && from.info.is_it && !to.info.is_cop && !to.is_beside_race) {
        passTag(ride, from, to);
    }
}

namespace {

void leaveBusted(Ride& ride, Rider& victim, RiderId cop) {
    if (!victim.info.racing) {
        return;
    }
    victim.info.busted = true;
    victim.info.racing = false;
    victim.is_out = true;
    victim.info.race_time += wholePart(ride.world.race.time * 100.0f);
    ride.send({.kind = RideEventKind::BUSTED, .rider = victim.machine.racer, .other = cop, .place = victim.body.body.pos});
}

}  // namespace

void bustRider(Ride& ride, Rider& victim, const Rider& cop) { leaveBusted(ride, victim, cop.machine.racer); }

void bustByMod(Ride& ride, Rider& victim) {
    leaveBusted(ride, victim, {});
    victim.body.health = 0;
}
