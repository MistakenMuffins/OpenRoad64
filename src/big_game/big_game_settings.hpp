// The Big Game's settings: its levels with their races, prizes and bikes. They are in mods/base/big_game, whose readme.md says what
// each is; the numbers there are those of the decomp's src/race/race_tables.c and src/menu/frontend.c.
#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/text_id.hpp"
#include "game/physics/weapon.hpp"
#include "game/riders/pick.hpp"
#include "game/world.hpp"

using Money = std::int64_t;
constexpr Money MOST_MONEY = 1'000'000'000'000;  // more than enough, and exact in a JSON file

constexpr int SHOP_RIDER_COUNT = 20;  // as RIDER_CHOICES in settings/race_choices.hpp; in files they count from 1

struct BigGameRace {
    std::string name;
    TextId track;
    std::vector<Money> prizes;  // by place; none for those behind
    RiderGroups riders{};       // without the police
    int police_riders = 0;
    float police_per_km = 0;
    float vehicles_per_km = 0;
    float people_per_km = 0;
    // Of a race that somebody has made in the World Editor. It pays like the others, but nobody needs it for the next level.
    bool is_extra = false;
    std::optional<int> bike_level;  // from 1: whose bikes the opponents ride; else that of the level
    std::optional<float> skill;     // of the opponents
    float aggression = 1;
    Weather weather;
    std::optional<float> sun_height;
};

struct ShopBike {
    TextId bike;
    Money price = 0;
    int rider = 0;  // who comes with it: PlayerChoice::rider
};

struct BigGameLevel {
    std::vector<BigGameRace> races;
    std::vector<ShopBike> shop;
    Money busted_fine = 0;
    Money repair_cost = 0;
    Weapon sports_weapon = Weapon::HANDS;  // what one gets on reaching the level, on a sports bike or a cruiser
    Weapon cruiser_weapon = Weapon::HANDS;
};

struct BigGameSettings {
    std::vector<BigGameLevel> levels;
    std::vector<ShopBike> last_shop;  // on the last level, as there is no next one
    std::vector<std::string> consolation_prizes;
    Money first_money = 2000;
    int save_places = 6;
    int longest_name = 11;
    int qualifying_places = 3;
    int bananas_from_level = 5;  // from 1
    float first_skill = 0.3f;    // of the opponents, at a level's beginning and end
    float last_skill = 0.7f;
    int rival_downed_bonus = 10;
    int police_knocked_out_bonus = 20;
    int person_hit_bonus = 1;
    Money join_dues = 100;
    Money rejoin_dues = 80;
    Money switch_dues = 120;
};

// Reads game.json and level_1.json, level_2.json... of that folder. Never fails: each of the `problems` says what was left out or
// has the usual value instead. Without any levels there is no Big Game.
BigGameSettings readBigGameSettings(const std::filesystem::path& folder, std::vector<std::string>& problems);

// The names of weapons in these files and in saved games: "lead_pipe".
std::string_view weaponName(Weapon weapon);
Weapon weaponNamed(std::string_view name);  // NONE if there is no such one

// The whole text of a file, or nothing if it can't be read.
std::optional<std::string> readTextFile(const std::filesystem::path& path);
