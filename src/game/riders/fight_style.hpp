// How somebody fights: "base:fight_16", with the original's numbers. RR_cpuAttack in cpu_attack.hpp goes by it. From
// FightStyle in the decomp's src/ai/racer.h.
#pragma once

#include "game/race/gang.hpp"

// Chances are from 0 to 1, times are seconds and distances are metres along the track. The defaults are nobody's.
struct FightStyle {
    float target_time = 0.5f;       // so often they look for somebody to go after
    float decide_delay_min = 5;     // so long they stay with it once they want to hit somebody or not
    float decide_delay_max = 10;
    float attack_delay_min = 0;     // from one attack to the next
    float attack_delay_max = 0;

    float main_chance = 1;          // to want to hit their main target, the first in the race
    float main_range = 20;          // closer than this they ride up to them ...
    float main_side = 1;            // ... and so far beside them
    float near_chance = 1;          // the same for the nearest rider
    float near_range = 15;
    float near_side = 1;
    float close_range = 0;          // closer than this ...
    float close_in = 0;             // ... they come so much nearer

    // Those chances are multiplied by these.
    float behind_chance = 0.5f;     // against all but the first player, while that one is ahead of them
    float usual_chance = 1;         // else
    float own_gang_chance = 0;      // the gang that the other one is from
    float rival_gang_chance = 1;
    float second_gang_chance = 0;   // the second gang of their own colors
    float second_rival_chance = 1;
    float solo_chance = 0.5f;       // those of their own colors who ride alone
    float solo_rival_chance = 1;
    float police_chance = 1;
    float no_gang_chance = 1;
    float player_chance = 1;
    float computer_chance = 0.5f;

    // What the other one did to them raises the chance: 1 doubles it.
    float bumped_grudge = 0;        // since that one was last put on the road
    float attacked_grudge = 0;
    float hit_grudge = 0;
    float knocked_out_grudge = 0;
    float ever_bumped_grudge = 0;   // in the whole race
    float ever_attacked_grudge = 0;
    float ever_hit_grudge = 0;
    float knockouts_grudge = 0;     // for each time
    float gang_attacked_grudge = 0;  // the same for what that one did to somebody of their own gang
    float gang_hit_grudge = 0;
    float gang_knocked_out_grudge = 0;
    float gang_ever_attacked_grudge = 0;
    float gang_ever_hit_grudge = 0;
    float gang_knockouts_grudge = 0;
    float react_delay = 0.5f;       // after a blow: time until they think about that one again

    float special_progress = 1;     // past this part of the race they may go for the other one's front wheel
    float special_chance = 0;
    float win_taunt_chance = 0.1f;  // to taunt after knocking somebody out
    float taunt_delay = 15;         // so long after a fight they may taunt as well ...
    float taunt_chance = 0.1f;      // ... with this chance
    float taunt_gap = 2;            // but not with somebody they want to hit closer than this
};

// What somebody's gang is to another rider's. NONE is somebody without one; UNKNOWN: one of the two isn't known.
enum class GangRelation { OWN, RIVAL, SECOND, SECOND_RIVAL, SOLO, SOLO_RIVAL, POLICE, NONE, UNKNOWN };
constexpr int GANG_RELATION_COUNT = 9;
