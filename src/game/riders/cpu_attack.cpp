#include "game/riders/cpu_attack.hpp"

#include <algorithm>
#include <cmath>

#include "game/physics/attack.hpp"
#include "game/race/grudges.hpp"
#include "game/race/rules.hpp"
#include "game/riders/lane.hpp"
#include "game/riders/ordered_target.hpp"

namespace {

constexpr RideButtons BLOW_BUTTONS = {RideButton::PUNCH, RideButton::BACKHAND, RideButton::KICK};

// What they can do: g_cpu_attacks in the decomp's src/ai/gang.c. The last one is the special one.
struct PlannedAttack {
    AttackMove move;
    bool is_held;  // they keep their arm up until the other one is in reach
    RideButtons buttons;
};
constexpr PlannedAttack ATTACKS[] = {
    {AttackMove::PUNCH_TAP, false, {RideButton::PUNCH}},       {AttackMove::PUNCH, true, {RideButton::PUNCH}},
    {AttackMove::BACKHAND_TAP, false, {RideButton::BACKHAND}}, {AttackMove::BACKHAND, true, {RideButton::BACKHAND}},
    {AttackMove::KICK_TAP, false, {RideButton::KICK}},         {AttackMove::KICK, true, {RideButton::KICK}},
    {AttackMove::WHEEL_JAM, true, {RideButton::PUNCH, RideButton::BACKHAND}},
};
constexpr int USUAL_ATTACK_COUNT = 6;

const PlannedAttack& nextAttack(const CpuState& cpu) {
    const PlannedAttack* const found = std::ranges::find(ATTACKS, cpu.next_attack, &PlannedAttack::move);
    return found != std::end(ATTACKS) ? *found : ATTACKS[0];
}

// --- Whom to hit ---

float gangChance(const FightStyle& fight, GangRelation relation) {
    switch (relation) {
        case GangRelation::OWN: return fight.own_gang_chance;
        case GangRelation::RIVAL: return fight.rival_gang_chance;
        case GangRelation::SECOND: return fight.second_gang_chance;
        case GangRelation::SECOND_RIVAL: return fight.second_rival_chance;
        case GangRelation::SOLO: return fight.solo_chance;
        case GangRelation::SOLO_RIVAL: return fight.solo_rival_chance;
        case GangRelation::POLICE: return fight.police_chance;
        case GangRelation::NONE: return fight.no_gang_chance;
        case GangRelation::UNKNOWN: break;
    }
    return fight.player_chance;  // the original looks beyond the end of its list, and that is what comes next
}

// For all that the other one has done to them and to their gang.
float grudgeAgainst(const CpuRider& self, const Rider& other) {
    const FightStyle& fight = self.fight;
    const RiderId own = self.rider.machine.racer;
    const Deed* const known = findDeed(other.deeds, own);
    const Deed deed = known != nullptr ? *known : Deed{};
    const GangDeed& gang = other.deeds.gangs[self.rider.gang];
    // For the whole race it is the gang with the rider's own number that counts; from the ninth rider on there is none.
    const GangDeed ever = own.index < GANG_COUNT ? other.deeds.gangs[static_cast<Gang>(own.index)] : GangDeed{};
    float grudge = 0;
    const auto add = [&](bool has_done_it, float by) { grudge += has_done_it ? by : 0.0f; };
    add(deed.bumped, fight.bumped_grudge);
    add(deed.attacked, fight.attacked_grudge);
    add(deed.hit, fight.hit_grudge);
    add(deed.knocked_out, fight.knocked_out_grudge);
    add(deed.ever_bumped, fight.ever_bumped_grudge);
    add(deed.ever_attacked, fight.ever_attacked_grudge);
    add(deed.ever_hit, fight.ever_hit_grudge);
    grudge += static_cast<float>(deed.knockouts) * fight.knockouts_grudge;
    add(gang.attacked, fight.gang_attacked_grudge);
    add(gang.hit, fight.gang_hit_grudge);
    add(gang.knocked_out, fight.gang_knocked_out_grudge);
    add(ever.ever_attacked, fight.gang_ever_attacked_grudge);
    add(ever.ever_hit, fight.gang_ever_hit_grudge);
    grudge += static_cast<float>(ever.knockouts) * fight.gang_knockouts_grudge;
    return grudge;
}

void chooseTargets(CpuRider& self) {
    constexpr float KEEP_GAP = 3;
    CpuState& cpu = self.cpu;
    const World& world = self.ride.world;
    if (cpu.target_time < world.race.time) {
        const auto keeps = [&](RiderId id) {
            const Rider* const target = self.find(id);
            return target != nullptr && wantsToHit(cpu, id) && std::fabs(RR_racerGap(world, self.rider, *target)) <= KEEP_GAP;
        };
        if (!keeps(cpu.main_target)) {
            cpu.main_target = RR_cpuMainTarget(self);
        }
        if (!keeps(cpu.near_target)) {
            cpu.near_target = self.rider.info.nearest;
        }
        cpu.target_time = world.race.time + self.fight.target_time;
    }
}

// Whether they want to hit that one, if it is time to think about it again.
void decide(CpuRider& self, RiderId id, float chance) {
    const Rider* const target = self.find(id);
    if (target == nullptr) {
        return;
    }
    CpuState& cpu = self.cpu;
    const FightStyle& fight = self.fight;
    const World& world = self.ride.world;
    CpuDecision& decision = decisionOn(cpu, id);
    if (decision.next_time < world.race.time) {
        Random& random = self.ride.randomOf(self.rider.machine.racer);
        chance *= gangChance(fight, world.content.riders.gang_relations[static_cast<std::size_t>(self.rider.gang)][static_cast<std::size_t>(target->gang)]);
        chance *= target->control == RiderControl::COMPUTER ? fight.computer_chance : fight.player_chance;
        chance += grudgeAgainst(self, *target) * chance;
        const Rider* const lead = self.find(cpu.lead_player);
        if (lead != nullptr) {
            chance = (target != lead && self.rider.order > lead->order ? fight.behind_chance : fight.usual_chance) * chance;
        }
        chance *= self.rider.info.is_cop ? 1 : world.rules.computer_riders.aggression;  // ours: 1 is the original
        decision.wants_hit = RR_rand01(random) < chance;
        decision.next_time = world.race.time + RR_randF(random, fight.decide_delay_max - fight.decide_delay_min) + fight.decide_delay_min;
    }
}

// --- When to strike ---

void planAttack(CpuRider& self) {
    const World& world = self.ride.world;
    Random& random = self.ride.randomOf(self.rider.machine.racer);
    const bool is_late = self.dist() / finishDist(self.ride.path, world.rules.mode) > self.fight.special_progress;
    const bool is_special = is_late && RR_rand01(random) < self.fight.special_chance;
    self.cpu.next_attack = is_special ? AttackMove::WHEEL_JAM : ATTACKS[RR_randI(random, USUAL_ATTACK_COUNT)].move;
}

bool isWithin(const CpuRider& self, const Rider& target, float metres) {
    return RR_vec2DistanceSq(RR_vec3ToVec2(target.body.body.pos), RR_vec3ToVec2(self.rider.body.body.pos)) < metres * metres;
}

// How far their hand and the other one will be apart when the blow lands.
float distanceAtBlow(CpuRider& self, const Rider& target, bool is_main) {
    const Rider& rider = self.rider;
    const PlannedAttack& next = nextAttack(self.cpu);
    const AttackMoveTuning& last = self.ride.tuning().attack_moves[rider.body.seat][rider.body.attack.timing];
    const Vec3f hand = RR_attackPoint(self, next.move);
    // Both are moved along with their own bike, so the time hardly matters: they strike as if the other one were as fast as
    // they are. It is the time of their last move, below 0 for an arm that is up.
    const float seconds = next.is_held ? (last.windup_end - last.hit_start) / last.speed : is_main ? last.hit_start / last.speed : 0.12f;
    return RR_vec3Distance(RR_racerPredictPoint(rider, hand, seconds), RR_racerPredictPoint(rider, target.body.body.pos, seconds));
}

float reachOf(const CpuRider& self, const Rider& target) {
    return self.ride.tuning().attack_moves[self.rider.body.seat][self.cpu.next_attack].radius + target.body.body.params.max_radius;
}

// With a button down. An arm that is up comes down when the blow would hit, or when nobody is on that side any more.
// False: they let go.
bool keepsHolding(CpuRider& self) {
    constexpr float BESIDE = 0.15f;
    constexpr float NEAR = 6;
    CpuState& cpu = self.cpu;
    const RiderAttack& attack = self.rider.body.attack;
    const auto let_go = [&] {
        cpu.next_attack = AttackMove::NONE;
        return false;
    };
    if (!nextAttack(cpu).is_held) {
        return let_go();
    }
    if (attack.timer <= attack.combo_window) {
        return true;  // or it would be a tap
    }
    const float offset = self.rider.path.offset;
    const bool is_side_left = (attack.side < 0) != ridesBackward(self.rider.orders);  // offsets are as the race goes
    const auto is_past = [&](const Rider* target) {
        return target == nullptr || (is_side_left ? offset > target->path.offset + BESIDE : offset < target->path.offset - BESIDE);
    };
    const auto [main, near] = wantedBy(self);
    // The original also waits beside somebody whom they don't want to hit any more.
    const bool is_ordered = orderedTarget(self.rider) != nullptr;
    if (is_past(is_ordered ? main : self.find(cpu.main_target)) && is_past(is_ordered ? near : self.find(cpu.near_target))) {
        return false;
    }
    // For the nearest one they don't wait until the blow would reach. First that: distanceAtBlow may take a random number.
    if (near != nullptr || (main != nullptr && isWithin(self, *main, NEAR) && distanceAtBlow(self, *main, true) < reachOf(self, *main))) {
        return let_go();
    }
    return true;
}

// With no button down. The arm goes up when somebody they want to hit is close; a quick blow is for when it would hit.
bool strikesNow(CpuRider& self) {
    constexpr float CLOSE = 3;
    constexpr float NEAR = 6;
    const bool is_held = nextAttack(self.cpu).is_held;
    const auto is_time_for = [&](const Rider* target, bool is_main) {
        return target != nullptr && (is_held ? isWithin(self, *target, CLOSE)
                                             : isWithin(self, *target, NEAR) && distanceAtBlow(self, *target, is_main) < reachOf(self, *target));
    };
    const auto [main, near] = wantedBy(self);
    return is_time_for(main, true) || is_time_for(near, false);
}

// Whether they taunt, if it is time for that. Then the time is over (-1) until something sets it again.
bool tauntsNow(CpuRider& self, float& time, float chance) {
    constexpr float MOST_LEAN = 0.3926991f;  // 22.5 degrees
    const Rider& rider = self.rider;
    if (time < 0 || time - self.ride.world.race.clock > 0) {
        return false;
    }
    time = -1;
    if (RR_rand01(self.ride.randomOf(rider.machine.racer)) > chance) {
        return false;
    }
    const bool wants_hit = orderedTarget(rider) != nullptr ? wantedBy(self).main != nullptr : wantsToHit(self.cpu, self.cpu.near_target);
    const bool is_in_fight = std::fabs(rider.info.nearest_gap) < self.fight.taunt_gap && wants_hit;
    return !is_in_fight && !(std::fabs(rider.machine.body.euler.x) > MOST_LEAN);
}

}  // namespace

const CpuDecision* findDecision(const CpuState& cpu, RiderId other) {
    const auto found = std::ranges::find(cpu.decisions, other, &CpuDecision::other);
    return found != cpu.decisions.end() ? &*found : nullptr;
}
CpuDecision& decisionOn(CpuState& cpu, RiderId other) {
    const auto found = std::ranges::find(cpu.decisions, other, &CpuDecision::other);
    return found != cpu.decisions.end() ? *found : cpu.decisions.emplace_back(CpuDecision{.other = other});
}
bool wantsToHit(const CpuState& cpu, RiderId other) {
    const CpuDecision* const decision = findDecision(cpu, other);
    return decision != nullptr && decision->wants_hit;
}

WantedRiders wantedBy(const CpuRider& self) {
    if (orderedTarget(self.rider) != nullptr) {
        return {orderedRider(self.ride.world, self.rider), nullptr};
    }
    return ownWantedBy(self);
}

WantedRiders ownWantedBy(const CpuRider& self) {
    const auto wanted = [&](RiderId id) { return wantsToHit(self.cpu, id) ? self.find(id) : nullptr; };
    return {wanted(self.cpu.main_target), wanted(self.cpu.near_target)};
}

RiderId ownTargetOf(const World& world, const Rider& rider) {
    RiderId nearest;
    float nearest_gap = NO_GAP;
    for (const RiderId id : {rider.cpu.main_target, rider.cpu.near_target}) {
        const Rider* const target = world.riders.find(id);
        const bool is_wanted = rider.control == RiderControl::COMPUTER && target != nullptr && wantsToHit(rider.cpu, id);
        if (const float gap = is_wanted ? std::fabs(RR_racerGap(world, rider, *target)) : NO_GAP; gap < nearest_gap) {
            nearest = id;
            nearest_gap = gap;
        }
    }
    return nearest;
}

void waitForNextAttack(CpuRider& self) {
    const FightStyle& fight = self.fight;
    self.cpu.attack_time = self.ride.world.race.clock + fight.attack_delay_min + RR_randF(self.ride.randomOf(self.rider.machine.racer), fight.attack_delay_max - fight.attack_delay_min);
}

void RR_cpuAttack(CpuRider& self, RideButtons& held) {
    // By steps, as in the original: with more of them a second they taunt sooner after it was time.
    constexpr std::uint32_t TAUNT_STEPS = 16;
    CpuState& cpu = self.cpu;
    const RaceState& race = self.ride.world.race;
    chooseTargets(self);
    if (self.ride.world.step % TAUNT_STEPS == self.rider.machine.racer.index % TAUNT_STEPS) {
        RR_cpuTaunt(self, held);
        RR_cpuWinTaunt(self, held);
    }
    decide(self, cpu.main_target, self.fight.main_chance);
    decide(self, cpu.near_target, self.fight.near_chance);
    // What they have decided stays theirs also while a mod has other plans.
    if (const Person* const person = orderedPerson(self.ride.world, self.rider)) {
        strikeAtPerson(self, *person, held);
        return;
    }
    if (cpu.next_attack == AttackMove::NONE) {
        planAttack(self);
    }
    const RideButtons buttons = nextAttack(cpu).buttons;
    if ((cpu.held_buttons & BLOW_BUTTONS) != RideButtons()) {
        if (keepsHolding(self)) {
            held = held | buttons;
        }
        return;
    }
    if (self.rider.body.attack.can_attack && cpu.attack_time < race.clock && strikesNow(self)) {
        held = held | buttons;
        waitForNextAttack(self);
    }
}

float RR_attackSide(CpuRider& self) {
    const RiderBody& body = self.rider.body;
    if (const Rider* const victim = orderedVictim(self.ride.world, self.rider)) {
        return sideTowards(self.rider, *victim, RR_vec3Sub(victim->body.body.pos, body.body.pos));
    }
    const Rider* const nearest = self.find(body.nearest);
    if (nearest == nullptr) {
        return RR_rand01(self.ride.randomOf(body.racer)) < 0.5f ? 1.0f : -1.0f;
    }
    const Rider* const next = self.find(body.next_nearest);
    const Rider& target = next != nullptr && isNearerEnemy(self.rider, *nearest, *next) ? *next : *nearest;
    return sideTowards(self.rider, target, RR_vec3Sub(target.body.body.pos, body.body.pos));
}

Vec3f RR_attackPoint(CpuRider& self, AttackMove move) {
    const RiderBody& rider = self.rider.body;
    const Axes& axes = rider.body.axes;
    Vec3f reach = self.ride.tuning().attack_moves[rider.seat][move].reach;
    reach.y *= RR_attackSide(self);
    return RR_vec3Add(rider.body.pos, RR_vec3Transform(reach, axes.x, axes.y, axes.z));
}

Vec3f RR_racerPredictPoint(const Rider& rider, const Vec3f& point, float seconds) {
    const Body& body = rider.machine.body;
    const Vec2f& accel = rider.cpu.smooth_accel;
    // The acceleration as in RR_racerPredictPos, and twice as much of it upwards. It makes no difference, see
    // distanceAtBlow.
    return {point.x + seconds * body.vel.x + seconds * accel.x * 0.5f, point.y + seconds * body.vel.y + seconds * accel.y * 0.5f,
            point.z + seconds * body.vel.z + seconds * body.accel.z};
}

// The first who hasn't finished yet. If they are that themselves, then the nearest one.
RiderId RR_cpuMainTarget(const CpuRider& self) {
    const World& world = self.ride.world;
    const int finished = finishedCount(world);
    const int left = racersLeft(world);
    if (self.rider.order != finished && left > 0 && static_cast<std::size_t>(finished) < world.race.order.size()) {
        return world.race.order[static_cast<std::size_t>(finished)].rider;
    }
    const Rider* const nearest = self.find(self.rider.info.nearest);
    return left >= 2 && nearest != nullptr && !nearest->info.finished ? self.rider.info.nearest : RiderId();
}

void RR_cpuTaunt(CpuRider& self, RideButtons& held) {
    if (tauntsNow(self, self.cpu.taunt_time, self.fight.taunt_chance)) {
        held.set(RideButton::TAUNT, true);
    }
}

void RR_cpuWinTaunt(CpuRider& self, RideButtons& held) {
    if (tauntsNow(self, self.cpu.win_taunt_time, self.fight.win_taunt_chance)) {
        held.set(RideButton::TAUNT, true);
        self.cpu.taunt_time = self.ride.world.race.clock + self.fight.taunt_delay * 2.0f;
    }
}
