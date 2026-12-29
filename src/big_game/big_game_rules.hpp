// The Big Game's rules: money, levels, gangs and weapons. From the decomp's src/race/race_end.c, src/race/race_load.c,
// src/menu/player.c and src/menu/frontend.c.
#pragma once

#include <map>
#include <optional>
#include <span>
#include <string>

#include "big_game_settings.hpp"
#include "core/json.hpp"
#include "game/core/enum_array.hpp"
#include "game/core/random.hpp"
#include "game/race/gang.hpp"
#include "game/world.hpp"

// A game being played: what is saved of it. Levels, races and riders count from 0.
struct BigGame {
    std::string name;
    std::size_t level = 0;
    std::size_t race = 0;  // the one that is chosen
    Money money = 0;
    TextId bike;  // none yet: he has to buy the first one
    bool is_cruiser = false;
    int rider = 0;
    Gang gang = Gang::NONE;
    Gang first_gang = Gang::NONE;  // that he ever joined
    EnumArray<std::uint8_t, Weapon, WEAPON_COUNT> weapons;
    Weapon in_hand = Weapon::HANDS;
    std::map<TextId, int> qualified;  // by the tracks of this level's races: how often
    // For the whole game.
    int times_qualified = 0;
    int times_busted = 0;
    int times_wrecked = 0;
    std::uint64_t race_time = 0;  // in 1/100 seconds
    Json::Object other_drawers;   // of a saved game: what others keep there stays
};

BigGame newBigGame(const BigGameSettings& settings);

int timesQualified(const BigGame& game, const BigGameRace& race);
bool isLevelDone(const BigGameSettings& settings, const BigGame& game);
// What winning it pays now: less each time.
Money prizeFor(const BigGame& game, const BigGameRace& race, std::size_t place);  // from 0
float opponentsSkill(const BigGameSettings& settings, const BigGame& game);

// --- The bike shop ---

// The first time it has this level's bikes, and then the next one's.
std::span<const ShopBike> shopFor(const BigGameSettings& settings, const BigGame& game);
// False if the shop doesn't have it or he can't pay. With the first bike he is in no gang and gets the level's weapon.
bool buyBike(const BigGameSettings& settings, BigGame& game, const TextId& bike, bool is_cruiser, int rider);

struct GangOffer {
    enum class Kind { JOIN, REJOIN, SWITCH };
    Kind kind = Kind::JOIN;
    Gang gang = Gang::NONE;  // THRASHERS or RUMBLERS
    Money dues = 0;
};
GangOffer gangOffer(const BigGameSettings& settings, const BigGame& game);  // of the gang that rides such bikes
bool joinGang(const BigGameSettings& settings, BigGame& game);              // false if he can't pay
void goSolo(BigGame& game);
// If he has qualified in all races and has a bike from the next level's shop: goes there, and gets its weapon.
bool levelUp(const BigGameSettings& settings, BigGame& game);

// --- After a race ---

struct RaceOutcome {
    enum class Kind { LEFT, FINISHED, BUSTED, WRECKED };
    Kind kind = Kind::LEFT;
    std::size_t place = 0;  // from 0
    std::uint32_t race_time = 0;
    int rivals_downed = 0;
    int police_knocked_out = 0;
    int people_hit = 0;
    EnumArray<std::uint8_t, Weapon, WEAPON_COUNT> weapons;
    Weapon in_hand = Weapon::HANDS;
};
// `has_given_up`: he quit after the start. As in the original that costs as much as a wreck, and counts as one. Before it, it is free.
RaceOutcome outcomeOf(const Rider& rider, bool has_given_up);

struct RaceResult {
    RaceOutcome::Kind kind = RaceOutcome::Kind::LEFT;
    std::size_t place = 0;
    bool is_qualified = false;
    Money prize = 0;
    Money bonus = 0;
    Money bill = 0;                 // the fine or the repair
    std::string consolation_prize;  // instead of money
    bool is_level_done = false;     // and then one of these
    bool needs_bike = false;
    bool is_level_up = false;
    bool is_game_won = false;
    bool is_game_over = false;  // he couldn't pay
};
// Pays, counts and moves on. Whoever left the race only keeps the weapons.
RaceResult finishRace(const BigGameSettings& settings, BigGame& game, const RaceOutcome& outcome, Random& random);
