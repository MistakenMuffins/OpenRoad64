// What the game modes mean for a race: from RR_raceLoadEnter and RR_pathNodesBuild in the decomp.
#pragma once

#include <format>
#include <string>

#include "game/race/track_path.hpp"
#include "game/world.hpp"

constexpr float CHEATER_SHARE = 0.05f;  // of the race; who skips that much is a cheater in the results

// Without a finish they go round and round until somebody has the score.
constexpr bool hasFinish(GameMode mode) { return mode != GameMode::TAG && mode != GameMode::DEATHMATCH; }
constexpr bool isCircuit(GameMode mode) {
    return mode == GameMode::ONE_LAP || mode == GameMode::THREE_LAPS || mode == GameMode::SEVEN_LAPS || !hasFinish(mode);
}
// After the first.
inline int lapsAfterFirst(const TrackPath& path, GameMode mode) {
    if (path.start == 0) {
        return 0;
    }
    return mode == GameMode::SEVEN_LAPS ? 6 : mode == GameMode::THREE_LAPS ? 2 : 0;
}
// How far it is to the finish, laps included.
inline float finishDist(const TrackPath& path, GameMode mode) {
    return path.path_length + static_cast<float>(lapsAfterFirst(path, mode)) * path.lap_length;
}

// Without a finish they go on until somebody has this score.
constexpr int DEATHMATCH_GOAL = 7;
constexpr int TAG_GOAL = 3;
constexpr bool hasScore(GameMode mode) { return mode == GameMode::PED_HUNT || mode == GameMode::COP || !hasFinish(mode); }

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
inline int finishedCount(const World& world) {
    int count = 0;
    for (const auto [id, rider] : world.riders) {
        count += rider.info.finished ? 1 : 0;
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
