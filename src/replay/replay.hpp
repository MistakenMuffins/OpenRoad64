// A whole race, kept to be watched again. The same race with the same input always goes the same way, so a replay is the
// World as it was at the start and what everybody pressed in each step. What else changed the race, such as a script, the
// host or the debug panel, is in it as the parts of the World that it changed.
//
// Now and then there is the whole World as well, so that one can jump to any moment without all the steps before it. Of a ride that goes
// on and on only the last half hour is kept.
//
//     ReplayRecorder recorder;
//     recorder.beginStep(world, inputs, {}, false);  // before each step
//     stepRace(world, map, inputs, events);
//     recorder.endStep(events);
//     Replay replay = recorder.take();
#pragma once

#include <cstdint>
#include <span>
#include <utility>
#include <vector>

#include "assets/world_map.hpp"
#include "game/physics/ride.hpp"
#include "game/world.hpp"
#include "mods/mod.hpp"
#include "net/race_watcher.hpp"
#include "net/world_parts.hpp"

struct ReplayStep {
    bool is_whole = false;  // `changes` are all that there is in the World
    std::vector<std::pair<PartKey, Bytes>> changes;  // before the step. Empty bytes: that thing goes
    std::vector<RiderInput> inputs;  // by slot
};

struct Crash {
    std::uint32_t step = 0;  // counts from 0, as Replay::steps
    RiderId rider;
    float strength = 0;  // how much there was to see
    bool operator==(const Crash&) const = default;
};

struct Replay {
    TextId track;
    GameMode mode = GameMode::THRASH;
    int steps_per_second = 0;
    std::vector<Mod> mods;         // it was ridden with; none if there were no scripts
    std::uint32_t content = 0;     // checksumOf() of the race's content
    std::vector<RiderId> own_riders;  // of the players at this PC
    std::vector<ReplayStep> steps;
    std::vector<Crash> crashes;    // in their order

    // Mods that aren't shared are in it without their files. Puts the player's `own` ones there. The ID of one that he doesn't have, or
    // only another version of; empty if all are there.
    std::string takeOwnMods(std::span<const Mod> own);

    float seconds() const { return steps_per_second > 0 ? static_cast<float>(steps.size()) / static_cast<float>(steps_per_second) : 0; }
};

class ReplayRecorder : public RaceWatcher {
public:
    void raceBegins() override { *this = {}; }
    void beginStep(const World& before, std::span<const RiderInput> inputs, std::span<const PartKey> changed, bool is_other) override;
    void endStep(std::span<const RideEvent> events) override;
    // All steps so far. Afterwards nothing is kept until another race begins. The mods, the content and the own riders are still missing.
    Replay take();

private:
    struct Impact {
        std::uint32_t step;
        RiderId rider;
        RideEventKind kind;
        float strength;
    };
    void forgetOldest();
    void rateCrashes();

    Replay m_replay;
    std::uint32_t m_steps_since_whole = 0;
    std::vector<Impact> m_impacts;
    bool m_is_taken = false;
};

// What the step begins with. False if that makes no sense, and then the World is of no use any more.
bool beginReplayStep(World& world, const WorldMap& map, const ReplayStep& step);
