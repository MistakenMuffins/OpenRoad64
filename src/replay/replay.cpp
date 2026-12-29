#include "replay.hpp"

#include <algorithm>
#include <map>

#include "game/physics/collisions.hpp"

namespace {

constexpr int SECONDS_PER_WHOLE = 10;
constexpr int SECONDS_KEPT = 30 * 60;
constexpr int SECONDS_OVER = 60;  // so many more come together before they go

bool isImpact(const RideEvent& event) {
    switch (event.kind) {
        case RideEventKind::HIT_GROUND:
        case RideEventKind::RIDER_IMPACT:
        case RideEventKind::BIKES_TOUCH:
        case RideEventKind::HIT_WALL:
        case RideEventKind::HIT_OBJECT:
        case RideEventKind::HIT_RIDER:
        case RideEventKind::RIDER_HIT_WALL:
        case RideEventKind::RIDER_HIT_OBJECT:
        case RideEventKind::HIT_VEHICLE:
        case RideEventKind::RIDER_HIT_VEHICLE:
        case RideEventKind::ROADKILL: return event.strength >= HARD_HIT;
        default: return false;
    }
}

}  // namespace

void ReplayRecorder::beginStep(const World& before, std::span<const RiderInput> inputs, std::span<const PartKey> changed, bool is_other) {
    if (m_is_taken) {
        return;
    }
    forgetOldest();
    if (m_replay.steps.empty()) {
        m_replay.track = before.track;
        m_replay.mode = before.rules.mode;
        m_replay.steps_per_second = before.rules.steps_per_second;
    }
    ReplayStep& step = m_replay.steps.emplace_back();
    step.is_whole = is_other || m_replay.steps.size() == 1 || m_steps_since_whole >= static_cast<std::uint32_t>(SECONDS_PER_WHOLE * before.rules.steps_per_second);
    if (step.is_whole) {
        for (auto& [key, part] : partsOf(before)) {
            step.changes.emplace_back(key, part);
        }
        m_steps_since_whole = 0;
    } else {
        for (const PartKey& key : changed) {
            step.changes.emplace_back(key, partOf(before, key));
        }
    }
    m_steps_since_whole++;
    step.inputs.assign(inputs.begin(), inputs.end());
}

// Up to a step with the whole World, as a replay can only begin with one.
void ReplayRecorder::forgetOldest() {
    std::vector<ReplayStep>& steps = m_replay.steps;
    const auto rate = static_cast<std::size_t>(m_replay.steps_per_second);
    if (steps.size() <= (SECONDS_KEPT + SECONDS_OVER) * rate) {
        return;
    }
    const auto first = std::ranges::find(steps.begin() + static_cast<std::ptrdiff_t>(steps.size() - SECONDS_KEPT * rate), steps.end(), true, &ReplayStep::is_whole);
    const auto gone = static_cast<std::uint32_t>(first - steps.begin());
    steps.erase(steps.begin(), first);
    const auto shift = [&](auto& moments) {
        std::erase_if(moments, [&](const auto& moment) { return moment.step < gone; });
        for (auto& moment : moments) {
            moment.step -= gone;
        }
    };
    shift(m_replay.crashes);
    shift(m_impacts);
}

void ReplayRecorder::endStep(std::span<const RideEvent> events) {
    if (m_replay.steps.empty()) {
        return;
    }
    const auto step = static_cast<std::uint32_t>(m_replay.steps.size() - 1);
    for (const RideEvent& event : events) {
        if (event.kind == RideEventKind::CRASH) {
            m_replay.crashes.push_back({step, event.rider});
        } else if (isImpact(event)) {
            m_impacts.push_back({step, event.rider, event.kind, event.strength});
        }
    }
}

// The hardest impact of each kind, all together: into a car, over it and along the road is more than the road alone.
void ReplayRecorder::rateCrashes() {
    constexpr float BEFORE = 0.5f, AFTER = 3;  // seconds
    const auto rate = static_cast<float>(m_replay.steps_per_second);
    for (Crash& crash : m_replay.crashes) {
        std::map<RideEventKind, float> hardest;
        for (const Impact& impact : m_impacts) {
            const float seconds = (static_cast<float>(impact.step) - static_cast<float>(crash.step)) / rate;
            if (impact.rider == crash.rider && seconds >= -BEFORE && seconds <= AFTER) {
                float& strength = hardest[impact.kind];
                strength = std::max(strength, impact.strength);
            }
        }
        for (const auto& [kind, strength] : hardest) {
            crash.strength += strength;
        }
    }
}

Replay ReplayRecorder::take() {
    rateCrashes();
    Replay replay = std::move(m_replay);
    raceBegins();
    m_is_taken = true;
    return replay;
}

std::string Replay::takeOwnMods(std::span<const Mod> own) {
    for (Mod& mod : mods) {
        if (mod.is_shared) {
            continue;
        }
        const auto found = std::ranges::find_if(own, [&](const Mod& other) { return other.info.id == mod.info.id && other.info.hash == mod.info.hash; });
        if (found == own.end()) {
            return mod.info.id;
        }
        std::map<std::string, std::string> chosen = std::move(mod.chosen);
        mod = *found;
        mod.chosen = std::move(chosen);
    }
    return "";
}

bool beginReplayStep(World& world, const WorldMap& map, const ReplayStep& step) {
    if (step.is_whole) {
        world.riders.clear();
        world.vehicles.clear();
        world.people.clear();
        world.objects.clear();
        world.shared_values.clear();
    }
    for (const auto& [key, part] : step.changes) {
        if (!setPart(world, key, part)) {
            return false;
        }
    }
    return step.changes.empty() || isWhole(world, map);
}
