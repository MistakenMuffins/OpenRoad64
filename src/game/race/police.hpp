// The police on bikes: when they come, where they wait, and how they leave. From RR_copSpawn and RR_racerPlaceRoadside in the
// decomp's src/race/race_setup.c.
//
// They are riders like all others, but not in the race: RacerInfo::is_cop, and never `racing`. Those of the computer
// (addComputerRiders) stay out of sight, Rider::is_active, until the race has one of them come. They then wait at the
// roadside, 333 metres ahead of the leading player, and set off when the first rider has passed. Whoever has crashed can come
// again further on. How many, how long and where is in PoliceRules; how hard one chases is in who they are, RiderCharacter.
// In modes with ModeRules::player_is_cop the players themselves are the police.
//
// What mods can have the computer's do instead, patrols and chases, is in patrol.hpp.
//
// They catch somebody by knocking him out: bustRider() in score.hpp. RR_racerCheckRespawn then ends the race for him. The fine
// belongs to the Big Game: finishRace() in big_game/big_game_rules.hpp takes it.
#pragma once

#include <optional>

#include "game/physics/ride.hpp"

// --- The computer's, along the track ---

// At the start of a race: how many come and where. Takes a random number if any do.
void planPolice(Ride& ride);
// Those that are due, by how far the leading player is.
void spawnPolice(Ride& ride, float leader_dist);

// --- Players as the police ---

// Where players are the police, whoever isn't on one of their bikes gets the sports bike, which is the original's only one for
// them, and everybody one of their uniforms. Others stay as they are.
void dressPolice(const World& world, Rider& rider);
// What somebody with these clothes wears as the police.
RiderFigure policeFigure(const RiderFigure& figure);
bool isPoliceBike(const TextId& bike);

// --- Every step ---

// After everybody has moved: who has chased long enough, whose siren is on, who is close enough to shout, and that no police and
// nobody whom they have busted decide a game of tag or a deathmatch.
void stepPolice(Ride& ride);
// A player who is the police does. Their siren is then heard for a while.
void copShouts(Ride& ride, Rider& cop);

// One who is after nobody, as a mod wants it.
inline bool isCalm(const Rider& cop) { return cop.police.duty == PoliceDuty::WAITING || cop.police.duty == PoliceDuty::PATROL; }
// Whether the siren would be on if they are the police and out: the computer's always, unless they are calm, a player's for 5
// seconds after a shout. A mod can switch it.
inline bool wantsSiren(const Rider& cop) {
    const bool is_usual = isSomebodys(cop) ? cop.police.siren_time > 0 : !isCalm(cop);
    return cop.police.siren == SirenChoice::USUAL ? is_usual : cop.police.siren == SirenChoice::ON;
}

// --- Anybody else, at any time of a race ---

// One of the computer's police comes to the roadside, `dist` metres along the track or, where nobody can stand, a little
// further on. Behind the first rider they set off at once. One who isn't out yet or has crashed, or else a new one: so there can
// be more than PoliceRules::most_riders. Nobody, if there is no such place or no police in the tables.
RiderId addPolice(Ride& ride, float dist);
// One of the computer's goes out of sight, and may come again. Nothing happens for others.
void removePolice(World& world, RiderId id);

inline bool isComputersPolice(const Rider& rider) { return rider.info.is_cop && !isSomebodys(rider); }

// --- Parts of it ---

// They can come, or come again somewhere else.
bool isFree(const World& world, const Rider& rider);
// Where somebody can be put, that far along the track or a little further on. So near behind it that nobody minds.
std::optional<float> standingPlaceFrom(const TrackPath& path, float dist);
// They are out from now on, and nothing is left of an earlier chase. False if nobody can be put there.
bool comeToRoadside(Ride& ride, Rider& cop, float dist);
// The same in their lane, riding.
bool comeRiding(Ride& ride, Rider& cop, float dist, float speed, bool is_backward);

// The first of the police who isn't out yet, or has crashed for a while, comes to that place. If nobody can stand there,
// nobody comes, but they are taken out of the race's order all the same, as in the original.
void RR_copSpawn(Ride& ride, float dist);
// Puts somebody at the right side of the road, stopped and turned a little towards it, at the beginning of the race's
// distances again. False if nobody can stand there; their standing is new all the same.
bool RR_racerPlaceRoadside(Ride& ride, Rider& rider, float dist);
