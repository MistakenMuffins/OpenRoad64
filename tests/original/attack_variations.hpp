// Riders in the middle of all kinds of attacks, for the tests that compare calls.
#pragma once

#include "calls.hpp"
#include "game/physics/attack.hpp"

// Any move with any weapon at any moment of it.
inline void varyAttack(Call& call, Random& random, Rider& rider) {
    const auto one_in = [&](int number) { return RR_randI(random, number) == 0; };
    const RideTuning& tuning = call.world().content.ride_tuning;
    RiderAttack& attack = rider.body.attack;
    for (int i = 2; i < WEAPON_COUNT; i++) {
        rider.machine.weapon_count.values[i] = static_cast<std::uint8_t>(one_in(3) ? RR_randI(random, WEAPON_MAX_CARRIED + 1) : 0);
    }
    attack.selected = static_cast<Weapon>(1 + RR_randI(random, WEAPON_COUNT - 1));
    if (attack.selected != Weapon::HANDS && rider.machine.weapon_count[attack.selected] == 0) {
        rider.machine.weapon_count[attack.selected] = 1;
    }
    rider.gang = static_cast<Gang>(1 + RR_randI(random, GANG_COUNT - 1));
    attack.power_up = static_cast<PowerUp>(one_in(2) ? RR_randI(random, POWER_UP_COUNT) : 0);
    attack.power_up_time = attack.power_up == PowerUp::NONE ? 0 : RR_randF(random, 2);
    call.world().race.everybodys_power = static_cast<PowerUp>(one_in(4) ? RR_randI(random, POWER_UP_COUNT) : 0);
    attack.attacking = !one_in(3);
    if (!attack.attacking) {
        attack.can_attack = !one_in(4);
        attack.blow_live = false;
        attack.time = 0;
        return;
    }
    constexpr std::uint8_t BUTTONS[] = {RideButtons{RideButton::PUNCH}.bits(), RideButtons{RideButton::BACKHAND}.bits(), RideButtons{RideButton::KICK}.bits(),
                                        RideButtons{RideButton::TAUNT}.bits(), RideButtons{RideButton::PUNCH, RideButton::BACKHAND}.bits()};
    attack.move = static_cast<AttackMove>(1 + RR_randI(random, ATTACK_MOVE_COUNT - 1));
    if (attack.move >= AttackMove::WEAPON && attack.selected == Weapon::HANDS) {
        attack.move = AttackMove::PUNCH;
    }
    attack.timing = attack.move;
    attack.weapon = isBetween(attack.move, AttackMove::PUNCH_TAP, AttackMove::KICK) ? Weapon::HANDS : attack.selected;
    attack.button = BUTTONS[RR_randI(random, 5)];
    attack.side = one_in(2) ? 1.0f : -1.0f;
    attack.timer = RR_randF(random, 0.5f);
    attack.time = one_in(10) ? 1 : RR_randF(random, 1);
    attack.anim_time = attack.time;
    attack.hold_from = one_in(3) ? tuning.attack_moves[rider.body.seat][attack.move].windup_end : 0;
    attack.can_attack = one_in(4);
    attack.blow_released = one_in(2);
    attack.blow_live = one_in(3);
    attack.blow_done = !attack.blow_live && one_in(3);
    attack.has_hit = one_in(4);
    attack.is_placed = !one_in(4);
    attack.direction = {RR_randF(random, 2) - 1, RR_randF(random, 2) - 1, RR_randF(random, 1) - 0.5f};
    RR_vec3Normalize(attack.direction);
    RR_attackSetDamage(tuning, attack);
    RR_weaponBodySetup(tuning, rider.body);
}

// A blow that lands about where the other one is, on the body or the bike.
inline void strikeAt(Call& call, Random& random, Rider& attacker, const Rider& victim) {
    varyAttack(call, random, attacker);
    RiderAttack& attack = attacker.body.attack;
    if (!attack.attacking) {
        return;
    }
    attack.blow_live = RR_randI(random, 5) != 0;
    attack.has_hit = RR_randI(random, 8) == 0;
    const int target = RR_randI(random, 3);
    Vec3f place = target == 0 ? victim.machine.wheel[WheelPlace::FRONT].pos : target == 1 ? victim.machine.body.pos : victim.body.body.pos;
    vary(random, place, 0.7f);
    Body& body = attack.body;
    body.pos = place;
    body.pos_next = RR_vec3Add(place, RR_vec3Scale(attack.direction, 1.2f));
    body.vel_next = RR_vec3Scale(attack.direction, 30);
    body.step = RR_vec3Sub(body.pos_next, body.pos);
    body.spheres_ready = false;
}
