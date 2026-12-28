#include "race_driver.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <string>
#include <utility>

#include "core/lang.hpp"
#include "debug/log.hpp"
#include "game/race/police.hpp"
#include "game/race/race_content.hpp"
#include "game/race/race_step.hpp"
#include "game/riders/pick.hpp"
#include "worlds/world_file.hpp"

LocalRace::LocalRace(const Assets& assets, const RaceChoices& choices, const OriginalBugs& bugs, std::optional<std::uint32_t> seed)
    : m_assets(assets), m_choices(choices), m_seed(seed) {
    m_world.content = raceContent(assets);
    setBugs(bugs);
    restart();
}

void LocalRace::restart() {
    std::vector<NewRider> riders;
    const int players = m_choices.demo ? 0 : m_choices.player_count;
    for (int i = 0; i < players; i++) {
        const PlayerChoice& choice = m_choices.players[i];
        const bool has_name = m_choices.big_game && !m_choices.big_game->name.empty();
        riders.push_back({has_name ? m_choices.big_game->name : langText("race.player", {{"n", std::to_string(i + 1)}}), choice.bike, RiderControl::PLAYER, figureOf(choice, m_world.content)});
    }
    m_race_number++;
    m_recorder.raceBegins();
    m_has_step = false;
    m_changed_steps = 0;
    m_world.rules = rulesOf(m_choices);
    m_world.random.seed = m_seed.value_or(static_cast<std::uint32_t>(SDL_GetPerformanceCounter()));
    m_riders.clear();
    if (!startRace(m_world, m_choices.track, riders)) {
        LOG_ERROR("race", "can't start on {}", m_choices.track.text());
        return;
    }
    for (auto [id, rider] : m_world.riders) {
        dressPolice(m_world, rider);
        m_riders.push_back(id);
        if (m_choices.big_game) {
            rider.gang = m_choices.big_game->gang;
            rider.first_weapons = m_choices.big_game->weapons;
            const Weapon in_hand = m_choices.big_game->in_hand;
            rider.first_weapon = rider.first_weapons[in_hand] > 0 ? in_hand : Weapon::HANDS;
        }
    }
    if (m_choices.demo) {
        addDemoRiders();
    } else {
        addComputerRiders(m_world, m_choices.big_game ? &m_choices.big_game->riders : nullptr);
    }
    LOG_INFO("race", "{} with {} players and {} computer riders, {} steps a second{}{}", m_choices.track.text(), m_riders.size(), m_world.riders.size() - m_riders.size(), m_choices.physics.steps_per_second,
             m_choices.physics.has_n64_jumps ? ", N64 jumps" : "", m_choices.handling == Handling::QUICK ? ", quick handling" : "");
}

// As in the original two gangs, of the same size. The first rider is watched.
void LocalRace::addDemoRiders() {
    const int count = m_world.rules.computer_riders.count;
    const RiderGroups groups = {(count + 1) / 2, count / 2};
    addComputerRiders(m_world, &groups);
    for (const auto [id, rider] : m_world.riders) {
        if (m_riders.empty() && !rider.info.is_cop) {
            m_riders.push_back(id);
        }
    }
}

bool LocalRace::canRestart() const {
    if (m_choices.demo) {
        return false;
    }
    const Rider* const rider = m_riders.empty() ? nullptr : m_world.riders.find(m_riders.front());
    return !m_choices.big_game || rider == nullptr || !(rider->info.finished || rider->info.busted || rider->info.wrecked);
}

void LocalRace::copyRace(World& from, World& to) {
    Content from_content = std::exchange(from.content, {});
    Content to_content = std::exchange(to.content, {});
    to = from;
    from.content = std::move(from_content);
    to.content = std::move(to_content);
}

void LocalRace::redo(std::span<const RiderInput> inputs, std::vector<RideEvent>& events) {
    copyRace(m_before, m_world);
    m_has_step = false;
    LocalRace::step(inputs, events);
}

void LocalRace::keepStep() {
    if (m_has_step && !m_choices.demo) {
        m_recorder.beginStep(m_before, m_inputs, {}, m_changed_steps > 0);
        m_recorder.endStep(m_events);
        m_changed_steps = std::max(m_changed_steps - 1, 0);
    }
    m_has_step = false;
}

// Without their scripts, which don't run in such a race.
void LocalRace::setWorlds(std::span<const Mod> mods) {
    m_worlds.clear();
    for (const Mod& mod : mods) {
        const auto world = mod.files.find(WORLD_FILE);
        if (world != mod.files.end() && mod.info.kind == ModKind::GAMEPLAY) {
            Mod only_world;
            only_world.info = {mod.info.id, mod.info.version, mod.info.kind, 0, {}};
            only_world.name = mod.name;
            only_world.files.insert(*world);
            m_worlds.push_back(std::move(only_world));
        }
    }
}

std::optional<Replay> LocalRace::takeReplay() {
    keepStep();
    Replay replay = m_recorder.take();
    if (replay.steps.empty()) {
        return std::nullopt;
    }
    replay.own_riders = m_riders;
    replay.mods = m_worlds;
    replay.content = checksumOf(m_world.content);
    return replay;
}

void LocalRace::step(std::span<const RiderInput> inputs, std::vector<RideEvent>& events) {
    keepStep();
    copyRace(m_world, m_before);
    m_inputs.assign(m_world.riders.size(), {});
    for (std::size_t i = 0; i < std::min(inputs.size(), m_riders.size()); i++) {
        m_inputs[m_riders[i].index] = inputs[i];
    }
    m_events.clear();
    stepRace(m_world, m_assets.world, m_inputs, m_events);
    events.insert(events.end(), m_events.begin(), m_events.end());
    m_has_step = true;
}

void LocalRace::setBugs(const OriginalBugs& bugs) {
    m_world.bugs = m_before.bugs = bugs.only(BugScope::IN_RACE);
    m_changed_steps = 2;
}

// The last step may be done again, from the race before it: that one has to change in the same way.
void LocalRace::edit(const RaceEdit& edit) {
    if (!canEdit()) {
        return;
    }
    edit(m_world, m_assets.world);
    m_changed_steps = 2;
    if (m_before.is_running) {
        std::swap(m_world.content, m_before.content);
        edit(m_before, m_assets.world);
        std::swap(m_world.content, m_before.content);
    }
}

void LocalRace::restartWith(const RaceChoices& choices, const OriginalBugs& bugs) {
    if (canEdit()) {
        m_choices = choices;
        setBugs(bugs);
        restart();
    }
}
