// How somebody fights: "base:fight_16", with the original's numbers. Only what the driving looks at, which rides up to
// those that RR_cpuAttack wants to hit. The rest of the table comes with the attacks.
#pragma once

struct FightStyle {
    float main_range = 20;  // metres along the track: closer than this they ride up to their main target ...
    float main_side = 1;    // ... and so far beside them
    float near_range = 15;  // the same for the nearest rider
    float near_side = 1;
    float close_range = 0;  // closer than this ...
    float close_in = 0;     // ... they come so much nearer
    float taunt_delay = 15;  // seconds until they taunt after a fight
};
