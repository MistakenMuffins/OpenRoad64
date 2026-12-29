#include "game/physics/hits.hpp"

#include "game/physics/attack.hpp"
#include "game/physics/bike_step.hpp"
#include "game/people/people.hpp"
#include "game/physics/collide.hpp"
#include "game/physics/weapons.hpp"
#include "game/race/grudges.hpp"
#include "game/race/rules.hpp"
#include "game/race/score.hpp"

namespace {

constexpr float BLAME_TIME = 2;  // seconds that a rider is to blame for whom he hit

void setBlame(Rider& victim, RiderId racer, int chain) {
    for (Blame* blame : {&victim.machine.blame, &victim.body.blame}) {
        blame->racer = racer;
        blame->chain = chain;
    }
}
void setBlameTime(Rider& victim) {
    victim.machine.blame.time = BLAME_TIME;
    victim.body.blame.time = BLAME_TIME;
}
void setLastHitter(Rider& victim, RiderId hitter) {
    victim.machine.blame.last_hitter = hitter;
    victim.body.blame.last_hitter = hitter;
}

// What mods make of it.
float damageScale(const Rider& attacker, const Rider& victim) { return attacker.machine.values.damage_dealt * victim.machine.values.damage_taken; }

// --- Events ---

RideEvent blowEvent(RideEventKind kind, const Rider& attacker, const Rider& victim, const Vec3f& place, float strength) {
    const RiderAttack& attack = attacker.body.attack;
    return {.kind = kind,
            .rider = victim.machine.racer,
            .other = attacker.machine.racer,
            .place = place,
            .velocity = attack.body.vel_next,
            .strength = strength,
            .weapon = attack.weapon,
            .move = attack.move};
}

bool canHit(const RiderAttack& attack) { return attack.blow_live && !attack.has_hit; }

// Whether the weapon, fist or foot touches a body in this step.
bool findBlow(RiderBody& attacker, Body& target, Hit& hit) {
    Body& weapon = attacker.attack.body;
    return RR_bodyNearBody(weapon, target, RR_vec3Distance(weapon.pos, target.pos)) && RR_bodyFindHit(weapon, target, hit);
}

}  // namespace

// --- Bikes and bodies ---

// It takes impulse^2 / 1000 of the health. If the attacker himself is out of control because of somebody
// else, that one is to blame, and the chain gets one longer.
void RR_racerRamRider(Ride& ride, Rider& attacker, Rider& victim, float impulse) {
    constexpr float HEALTH_PER_IMPULSE_SQ = 0.001f;
    RiderBody& body = victim.body;
    if (!body.on_bike || !(body.health > 0)) {
        return;
    }
    const float scale = damageScale(attacker, victim);
    if (impulse < body.max_health || scale < 1) {
        const float damage = impulse < body.max_health ? impulse * impulse * HEALTH_PER_IMPULSE_SQ : body.max_health;
        body.health -= damage * scale;
        if (body.health < 0) {
            body.health = 0;
        }
    } else {
        body.health = 0;
    }
    const RiderId attacker_id = attacker.machine.racer;
    const Blame to_blame = attacker.machine.blame;
    const bool is_chain = to_blame.racer && to_blame.racer != attacker_id;
    setLastHitter(victim, attacker_id);
    if (body.health == 0) {
        RR_grudgeKnockout(ride, attacker, victim);
        // ORIGINAL BUG: in a chain the points go to the attacker, although the one who began it is to blame.
        Rider* const starter = is_chain && !ride.has(OriginalBug::CHAIN_POINT_TO_LAST) ? ride.world.riders.find(to_blame.racer) : nullptr;
        RR_scoreKnockout(ride, starter != nullptr ? *starter : attacker, victim);
        if (is_chain) {
            setBlame(victim, to_blame.racer, to_blame.chain + 1);
        } else {
            setBlame(victim, attacker_id, 0);
        }
        ride.send({.kind = RideEventKind::KNOCKED_OUT, .rider = body.racer, .other = attacker_id, .place = body.body.pos, .velocity = body.body.vel, .strength = impulse});
        return;
    }
    setBlameTime(victim);
    if (is_chain && to_blame.racer != body.racer) {
        setBlame(victim, to_blame.racer, to_blame.chain + 1);
    } else {
        setBlame(victim, {}, 0);
    }
}

void RR_racerNoteBump(const Rider& attacker, Rider& victim) {
    if (!victim.body.on_bike || !(victim.body.health > 0) || victim.machine.blame.racer) {
        return;
    }
    const RiderId attacker_id = attacker.machine.racer;
    const Blame& to_blame = attacker.machine.blame;
    setLastHitter(victim, attacker_id);
    setBlameTime(victim);
    if (!to_blame.racer) {
        setBlame(victim, {}, 0);
    } else if (to_blame.racer != attacker_id && to_blame.racer != victim.machine.racer) {
        setBlame(victim, to_blame.racer, to_blame.chain + 1);
    } else {
        setBlame(victim, attacker_id, 0);
    }
}

// --- Blows on riders ---

void RR_attackHitRacer(Ride& ride, Rider& attacker, Rider& victim, float damage) {
    const RiderAttack& attack = attacker.body.attack;
    const AttackMoveTuning& move = ride.tuning().attack_moves[attacker.body.seat][attack.timing];
    RiderBody& body = victim.body;
    if (!body.on_bike || !(body.health > 0)) {
        return;
    }
    // These take time instead of health.
    const auto daze = [&](float& time, RideEventKind kind) {
        time = damage;
        body.daze_timer = ride.length.seconds;
        ride.send(blowEvent(kind, attacker, victim, body.body.pos, damage));
        damage = 0;
    };
    if (move.stuns) {
        daze(body.stun_time, RideEventKind::STUNNED);
    }
    if (move.blinds) {
        daze(body.blind_time, RideEventKind::BLINDED);
    }
    damage *= damageScale(attacker, victim);
    if (damage < body.max_health) {
        body.health -= damage;
        if (body.health < 0) {
            body.health = 0;
        }
    } else {
        body.health = 0;
    }
    const RiderId attacker_id = attacker.machine.racer;
    if (body.health == 0) {
        // Before the bust, as in the original: the last message is the one that stays.
        ride.send(blowEvent(RideEventKind::KNOCKED_OUT, attacker, victim, body.body.pos, damage));
        RR_scoreKnockout(ride, attacker, victim);
        RR_grudgeKnockout(ride, attacker, victim);
        if (victim.gang == Gang::COPS) {
            attacker.police_knocked_out++;
        } else if (victim.gang != attacker.gang) {
            attacker.rivals_downed++;
        }
        if (attacker.gang == Gang::COPS) {
            bustRider(ride, victim, attacker);
        }
        setBlame(victim, attacker_id, 0);
    } else {
        RR_grudgeHit(ride, attacker, victim);
        setBlameTime(victim);
        setBlame(victim, {}, 0);
    }
    setLastHitter(victim, attacker_id);
}

void RR_riderTakeWeapon(Ride& ride, Rider& taker, Rider& loser, Weapon weapon) {
    RR_riderAddWeapon(taker, weapon);
    taker.body.attack.has_hit = true;
    removeWeapon(loser, weapon);
    loser.body.attack.has_hit = true;
    ride.send({.kind = RideEventKind::WEAPON_STOLEN, .rider = loser.machine.racer, .other = taker.machine.racer, .place = loser.body.attack.body.pos, .weapon = weapon});
}

namespace {

// An empty hand takes the other one's weapon. Both blows are used up.
void takeWeapons(Ride& ride, Rider& a, Rider& b) {
    RiderAttack& attack_a = a.body.attack;
    RiderAttack& attack_b = b.body.attack;
    const auto is_empty = [](const RiderAttack& attack) { return attack.selected == Weapon::HANDS; };
    const auto can_take = [&](const RiderAttack& taker, const RiderAttack& loser) {
        return is_empty(taker) && (taker.move == AttackMove::PUNCH_TAP || taker.move == AttackMove::PUNCH) && loser.move >= AttackMove::WEAPON;
    };
    if (!canHit(attack_a) || !canHit(attack_b) || !(is_empty(attack_a) || is_empty(attack_b))) {
        return;
    }
    Hit hit;
    if (!findBlow(b.body, attack_a.body, hit)) {
        return;
    }
    if (can_take(attack_a, attack_b)) {
        RR_riderTakeWeapon(ride, a, b, attack_b.weapon);
    } else if (can_take(attack_b, attack_a)) {
        RR_riderTakeWeapon(ride, b, a, attack_a.weapon);
    }
}

void strike(Ride& ride, Rider& attacker, Rider& victim) {
    constexpr float IMPULSE_PART = 0.15f;       // of the touch, that hurts like a bike
    constexpr float COMPUTER_ON_PLAYER = 0.75f;  // where several play
    RiderAttack& attack = attacker.body.attack;
    RiderBody& body = victim.body;
    Hit hit;
    if (!canStrike(ride, attacker) || !findBlow(attacker.body, body.body, hit)) {
        return;
    }
    const float health_before = body.health;
    const bool was_on = body.on_bike;
    const auto first_event = static_cast<std::ptrdiff_t>(ride.events.size());
    RR_racerRamRider(ride, attacker, victim, IMPULSE_PART * RR_bodyPairImpulse(attack.body, body.body, hit));
    RR_attackPushBody(ride, attacker.body, body.body, hit);
    const float power = withPower(ride, attack, 1, 2, 4);
    const bool is_mild = playerCount(ride.world) >= 2 && attacker.control == RiderControl::COMPUTER && victim.control == RiderControl::PLAYER;
    const float damage = is_mild ? power * COMPUTER_ON_PLAYER * attack.damage : power * attack.damage;
    const AttackMoveTuning& move = ride.tuning().attack_moves[attacker.body.seat][attack.timing];
    const bool takes_health = body.on_bike && body.health > 0 && damage > 0 && !move.stuns && !move.blinds;
    RR_attackHitRacer(ride, attacker, victim, damage);
    attack.has_hit = true;
    RideEvent blow = blowEvent(RideEventKind::BLOW, attacker, victim, hit.place, health_before - body.health);
    blow.normal = hit.normal;
    blow.knocks_out = was_on && health_before > 0 && body.health == 0;
    blow.is_silent = !takes_health;  // STUNNED and BLINDED have the sounds of the others
    ride.events.insert(ride.events.begin() + first_event, blow);  // before what it has led to
}

}  // namespace

bool canStrike(const Ride& ride, const Rider& attacker) {
    const RiderAttack& attack = attacker.body.attack;
    return canHit(attack) && ride.tuning().attack_moves[attacker.body.seat][attack.timing].hits_rider;
}

void strikePerson(Ride& ride, Rider& attacker, PersonId id) {
    Person& person = *ride.world.people.find(id);
    RiderAttack& attack = attacker.body.attack;
    Hit hit;
    if (!findBlow(attacker.body, person.body, hit)) {
        return;
    }
    RR_bodyPairImpulse(attack.body, person.body, hit);
    RR_attackPushBody(ride, attacker.body, person.body, hit);
    ride.send({.kind = RideEventKind::PERSON_STRUCK, .rider = attacker.machine.racer, .person = id, .place = hit.place, .normal = hit.normal,
               .strength = attack.damage, .weapon = attack.weapon, .move = attack.move});
    RR_attackHitProp(ride, attacker, id, attack.damage);
    attack.has_hit = true;
}

void blowsBetween(Ride& ride, Rider& a, Rider& b) {
    takeWeapons(ride, a, b);
    strike(ride, a, b);
    strike(ride, b, a);
}

// --- Blows on bikes ---

void RR_racerJamWheel(Ride& ride, Rider& attacker, Rider& victim) {
    constexpr float PUSH_FORWARD = 0.4f;  // times mass and speed, all of these
    constexpr float PUSH_UP = 0.165f;
    constexpr float PITCH = 0.125f;
    Bike& bike = victim.machine;
    Body& body = bike.body;
    BikeWheel& front = bike.wheel[WheelPlace::FRONT];
    front.jammed = true;
    front.jam_timer = 0;
    front.omega = 0;
    if (front.state == WheelState::ROLLING) {
        RR_bikeWheelStartSlide(front);
    }
    bike.wheel[WheelPlace::REAR].new_state = WheelState::AIR;
    const bool is_thrown = bike.state == BikeState::RIDING;
    if (is_thrown) {
        const float power = withPower(ride, attacker.body.attack, 1, 1.25f, 1.5f);
        const auto along = [&](const Vec3f& axis, float part) { return RR_vec3Scale(axis, power * part * body.params.mass * body.speed); };
        body.impulse = RR_vec3AddMaxLength(body.impulse, along(bike.forward_axis, PUSH_FORWARD));
        body.impulse = RR_vec3AddMaxLength(body.impulse, along(bike.normal_axis, PUSH_UP));
        body.ang_impulse = RR_vec3AddMaxLength(body.ang_impulse, along(bike.side_axis, PITCH));
    }
    setBlameTime(victim);
    setBlame(victim, {}, 0);
    // ORIGINAL BUG: every other hit notes who it was. So nobody gets the points if the victim crashes by it.
    if (!ride.has(OriginalBug::WHEEL_JAMS_BLAME_NOBODY)) {
        setLastHitter(victim, attacker.machine.racer);
    }
    RideEvent jam = blowEvent(RideEventKind::WHEEL_JAMMED, attacker, victim, front.pos, body.speed);
    jam.is_silent = !is_thrown;
    ride.send(jam);
}

void RR_racerNoteBikeBlow(const Rider& attacker, Rider& victim) {
    if (victim.body.on_bike && victim.body.health > 0) {
        setLastHitter(victim, attacker.machine.racer);
        setBlameTime(victim);
        setBlame(victim, attacker.machine.racer, -1);
    }
}

void blowOnBike(Ride& ride, Rider& attacker, Rider& victim) {
    RiderAttack& attack = attacker.body.attack;
    Body& bike = victim.machine.body;
    Hit hit;
    if (!canHit(attack)) {
        return;
    }
    if (attack.timing == AttackMove::KICK_TAP) {
        if (findBlow(attacker.body, bike, hit)) {
            float impulse = RR_bodyPairImpulse(attack.body, bike, hit);
            impulse += RR_attackPushBody(ride, attacker.body, bike, hit);
            RR_racerNoteBikeBlow(attacker, victim);
            attack.has_hit = true;
            RideEvent blow = blowEvent(RideEventKind::BIKE_KICKED, attacker, victim, hit.place, impulse);
            blow.normal = hit.normal;
            ride.send(blow);
        }
    } else if (ride.tuning().attack_moves[attacker.body.seat][attack.timing].jams_wheel) {
        if (findBlow(attacker.body, bike, hit) && hit.other_sphere == static_cast<int>(BikeSphere::FRONT_WHEEL)) {
            RR_racerJamWheel(ride, attacker, victim);
            attack.has_hit = true;
            removeWeapon(attacker, attack.weapon);
        }
    }
}
