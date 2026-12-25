// What riders have done to each other: the computer's riders decide by it whom they hit. From RacerStatus in the
// decomp's src/ai/racer.h and the RR_grudge functions of src/ai/fight.c.
#pragma once

#include <cstdint>
#include <vector>

#include "game/core/enum_array.hpp"
#include "game/race/gang.hpp"
#include "game/rider_id.hpp"

struct Ride;
struct Rider;

// What one rider did to another one, lately (since he was last put on the road) and in the whole race.
struct Deed {
    RiderId victim;
    bool bumped = false;
    bool attacked = false;  // struck out near him
    bool hit = false;
    bool knocked_out = false;
    bool ever_bumped = false;
    bool ever_attacked = false;
    bool ever_hit = false;
    std::uint32_t knockouts = 0;
};
// The same against anybody of a gang.
struct GangDeed {
    bool attacked = false;
    bool hit = false;
    bool knocked_out = false;
    bool ever_attacked = false;
    bool ever_hit = false;
    std::uint32_t knockouts = 0;
};
struct Deeds {
    std::vector<Deed> riders;  // only those to whom he did something
    EnumArray<GangDeed, Gang, GANG_COUNT> gangs;
};

// Null if he did nothing to that one yet.
const Deed* findDeed(const Deeds& deeds, RiderId victim);
// Forgets what was lately; what counts for the whole race stays.
void forgetLately(Deeds& deeds);

// These also make computer riders think sooner about hitting back (CpuState::decisions). Both taunt later after a bump or an
// attack, and whoever knocks somebody out may taunt right away.
void RR_grudgeBump(Ride& ride, Rider& a, Rider& b);
void RR_grudgeAttack(Ride& ride, Rider& attacker, Rider& target);  // only if they are near
void RR_grudgeHit(Ride& ride, Rider& attacker, Rider& victim);
void RR_grudgeKnockout(Ride& ride, Rider& attacker, const Rider& victim);
