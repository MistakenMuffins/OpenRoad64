// What the game modes mean for a race: from RR_raceLoadEnter and RR_pathNodesBuild in the decomp.
#pragma once

#include <array>
#include <cstddef>
#include <format>
#include <string>

#include "game/race/track_path.hpp"
#include "game/world.hpp"

constexpr float CHEATER_SHARE = 0.05f;  // of the race; who skips that much is a cheater in the results

// All that a mode changes in a race, but for its place in menus. The race asks here and never for a mode by name, so that a
// new one is a new line.
struct ModeRules {
    GameMode mode = GameMode::THRASH;
    int laps_after_first = 0;
    bool is_circuit = false;
    bool has_finish = true;     // without one they go round and round until somebody has goal_score
    bool has_score = false;
    int goal_score = 0;         // that ends the race; 0: none does
    bool first_finish_ends = false;  // nobody else gets to finish
    bool scores_downs = false;  // a point for each rider that somebody brings down
    bool scores_laps = false;   // and one for each round
    bool scores_people = false;  // and one for each of the people at the road that somebody knocks over
    int people_at_start = 0;    // so many stand there from the beginning
    int people_at_finish = 0;   // and at the finish
    bool is_tag = false;        // one is it, and everybody hits with QUAD_DAMAGE
    bool player_is_cop = false;  // players bust the others, and aren't in the race themselves
    bool keeps_health = true;   // false: whoever crashes gets a bike in full health, so nobody is ever wrecked
    bool has_repairs = true;    // among the pickups that come during the race
    bool always_spawns_pickups = false;  // also for a single player
    Weapon first_weapon = Weapon::NONE;  // NONE: the level's
    bool roams = false;         // no race at all: after the start they ride where they like, on any road of the world. See roam.hpp
};
constexpr std::array<ModeRules, GAME_MODE_COUNT> MODE_RULES = {{
    {.mode = GameMode::THRASH},
    {.mode = GameMode::ONE_LAP, .is_circuit = true},
    {.mode = GameMode::THREE_LAPS, .laps_after_first = 2, .is_circuit = true},
    {.mode = GameMode::SEVEN_LAPS, .laps_after_first = 6, .is_circuit = true},
    {.mode = GameMode::PED_HUNT, .has_score = true, .first_finish_ends = true, .scores_people = true, .people_at_start = 4,
     .people_at_finish = 4, .keeps_health = false, .has_repairs = false},
    {.mode = GameMode::DEATHMATCH, .is_circuit = true, .has_finish = false, .has_score = true, .goal_score = 7, .scores_downs = true,
     .scores_laps = true, .keeps_health = false, .has_repairs = false, .first_weapon = Weapon::PIPE_WRENCH},
    {.mode = GameMode::TAG, .is_circuit = true, .has_finish = false, .has_score = true, .goal_score = 3, .is_tag = true,
     .keeps_health = false, .has_repairs = false, .first_weapon = Weapon::HAMMER},
    {.mode = GameMode::COP, .has_score = true, .player_is_cop = true, .has_repairs = false, .always_spawns_pickups = true},
    {.mode = GameMode::FREE_ROAM, .has_finish = false, .keeps_health = false, .has_repairs = false, .roams = true},
}};
constexpr const ModeRules& modeRules(GameMode mode) { return MODE_RULES[static_cast<std::size_t>(mode)]; }
inline const ModeRules& modeRules(const World& world) { return modeRules(world.rules.mode); }
static_assert([] {
    for (std::size_t i = 0; i < MODE_RULES.size(); i++) {
        if (MODE_RULES[i].mode != static_cast<GameMode>(i)) {
            return false;
        }
    }
    return true;
}(), "MODE_RULES has the order of GameMode");

constexpr bool hasFinish(GameMode mode) { return modeRules(mode).has_finish; }
constexpr bool isCircuit(GameMode mode) { return modeRules(mode).is_circuit; }
// Free roam can begin on any track; the others are for circuits, or for roads.
constexpr bool fitsTrack(GameMode mode, bool is_circuit_track) { return modeRules(mode).roams || isCircuit(mode) == is_circuit_track; }
constexpr bool hasScore(GameMode mode) { return modeRules(mode).has_score; }
// After the first.
inline int lapsAfterFirst(const TrackPath& path, GameMode mode) {
    return path.start == 0 ? 0 : modeRules(mode).laps_after_first;
}
// How far it is to the finish, laps included.
inline float finishDist(const TrackPath& path, GameMode mode) {
    return path.path_length + static_cast<float>(lapsAfterFirst(path, mode)) * path.lap_length;
}

inline std::string raceTimeText(int hundredths) {  // "1:23.45"
    return std::format("{}:{:02}.{:02}", hundredths / 6000, hundredths / 100 % 60, hundredths % 100);
}

// --- Who is there ---

inline int playerCount(const World& world) {
    int count = 0;
    for (const auto [id, rider] : world.riders) {
        count += rider.control == RiderControl::PLAYER ? 1 : 0;
    }
    return count;
}
// Still in the race.
inline int racersLeft(const World& world) {
    int count = 0;
    for (const auto [id, rider] : world.riders) {
        count += rider.info.racing ? 1 : 0;
    }
    return count;
}
inline int playersLeft(const World& world) {
    int count = 0;
    for (const auto [id, rider] : world.riders) {
        count += rider.info.racing && rider.control == RiderControl::PLAYER ? 1 : 0;
    }
    return count;
}
// The players are all wrecked or busted, and the race is for the others now: RaceRules::goes_on_without_players.
inline bool goesOnWithoutPlayers(const World& world) {
    if (!world.rules.goes_on_without_players) {
        return false;
    }
    bool has_players = false;
    for (const auto [id, rider] : world.riders) {
        if (rider.control != RiderControl::PLAYER) {
            continue;
        }
        has_players = true;
        if (!rider.info.wrecked && !rider.info.busted) {
            return false;
        }
    }
    return has_players;
}
inline int finishedCount(const World& world) {
    int count = 0;
    for (const auto [id, rider] : world.riders) {
        count += rider.info.finished ? 1 : 0;
    }
    return count;
}
inline int bustedCount(const World& world) {
    int count = 0;
    for (const auto [id, rider] : world.riders) {
        count += rider.info.busted ? 1 : 0;
    }
    return count;
}
// Without the police who haven't come yet.
inline int activeCount(const World& world) {
    int count = 0;
    for (const auto [id, rider] : world.riders) {
        count += rider.is_active ? 1 : 0;
    }
    return count;
}
// The first by his ID: the original's racer 0. Null if there is none.
template <typename AnyWorld>
auto* firstPlayer(AnyWorld& world) {
    for (auto [id, rider] : world.riders) {
        if (rider.control == RiderControl::PLAYER) {
            return &rider;
        }
    }
    return static_cast<decltype(world.riders.find(RiderId()))>(nullptr);
}
