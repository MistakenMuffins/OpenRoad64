#include "race_driver.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <iterator>
#include <string>
#include <utility>

#include "core/lang.hpp"
#include "debug/log.hpp"
#include "game/race/police.hpp"
#include "game/race/race_content.hpp"
#include "game/race/race_step.hpp"
#include "game/riders/pick.hpp"
#include "worlds/map_set.hpp"

namespace {

// Of a mod without scripts, options, buttons and new looks for the game's things the replay only needs what is in the world.
// But whole are also those whose models or animations are used by the scripts of others, which name them.
std::vector<Mod> forReplay(std::span<const Mod> mods, const TextId& track) {
    const auto isNamed = [&](const Mod& mod) {
        return std::ranges::any_of(mods, [&](const Mod& other) {
            return &other != &mod && other.info.id != "base" && std::ranges::any_of(other.files, [&](const auto& file) {
                return (file.first.ends_with(".lua") || file.first.starts_with("effects/")) && file.second.find(mod.info.id + ":") != std::string::npos;
            });
        });
    };
    std::vector<Mod> worlds = onlyWorldsAndMap(mods, track);
    std::vector<Mod> result;
    for (const Mod& mod : mods) {
        const auto world = std::ranges::find(worlds, mod.info.id, [](const Mod& only) { return only.info.id; });
        const bool is_whole = mod.info.id != "base" && (mod.files.contains("main.lua") || !mod.options.empty() || !mod.inputs.empty() || !mod.replaces.empty() || !mod.sound_groups.empty() || !mod.songs.empty() || isNamed(mod));
        if (!is_whole && world == worlds.end()) {
            continue;
        }
        if (!mod.is_shared) {  // the player's own one is taken when he watches it
            Mod& own = result.emplace_back();
            own.info = mod.info;
            own.name = mod.name;
            own.is_shared = false;
            own.options = mod.options;  // else what was chosen isn't written
            own.chosen = mod.chosen;
            continue;
        }
        result.push_back(is_whole ? mod : std::move(*world));
    }
    return result;
}

}  // namespace

LocalRace::LocalRace(const Assets& assets, const RaceChoices& choices, const OriginalBugs& bugs, std::optional<std::uint32_t> seed, std::span<const Mod> mods)
    : m_assets(assets), m_choices(choices), m_seed(seed) {
    m_world.content = raceContent(assets);
    setBugs(bugs);
    if (loadMods(mods)) {
        restart();
    }
}

bool LocalRace::loadMods(std::span<const Mod> mods) {
    std::ranges::copy_if(mods, std::back_inserter(m_mods), [](const Mod& mod) { return mod.info.kind == ModKind::GAMEPLAY; });
    if (m_mods.empty()) {
        return true;
    }
    m_scripts = makeLuaScripts();
    std::string error;
    if (!m_scripts->load(m_mods, m_world, error)) {
        LOG_WARNING("race", "a mod doesn't load: {}", error);
        m_problem = langText("race.mod_failed", {{"problem", error}});
        return false;
    }
    if (!m_scripts->wantsEvents()) {
        m_scripts.reset();
    }
    return true;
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
    m_changed.clear();
    m_script_steps.raceBegins();
    m_world.rules = rulesOf(m_choices);
    m_world.random.seed = m_seed.value_or(static_cast<std::uint32_t>(SDL_GetPerformanceCounter()));
    drawSky(m_world.rules, !m_choices.sun_height, !m_choices.weather, m_world.random.seed);
    m_riders.clear();
    if (!startRace(m_world, m_choices.track, riders)) {
        LOG_ERROR("race", "can't start on {}", m_choices.track.text());
        return;
    }
    for (auto [id, rider] : m_world.riders) {
        dressPolice(m_world, rider);
        rider.first_weapon = m_choices.players[m_riders.size()].weapon;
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
    return !m_choices.big_game || m_world.race.phase == RacePhase::COUNTDOWN;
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
        m_recorder.beginStep(m_before, m_inputs, m_changed, m_changed_steps > 0);
        m_recorder.endStep(m_events);
        m_changed_steps = std::max(m_changed_steps - 1, 0);
    }
    m_has_step = false;
}

void LocalRace::runScripts() {
    m_changed.clear();
    if (m_scripts == nullptr) {
        return;
    }
    const WorldParts before = partsOf(m_world);
    m_script_steps.run(*m_scripts, m_world, m_assets.world.zones, m_events);
    tidyWorld(m_world);
    const WorldParts after = partsOf(m_world);
    for (const auto& [key, part] : before) {
        if (!after.contains(key)) {
            m_changed.push_back(key);
        }
    }
    for (const auto& [key, part] : after) {
        const auto known = before.find(key);
        if (known == before.end() || known->second != part) {
            m_changed.push_back(key);
        }
    }
    if (hasRaceRequest(m_world)) {
        const std::optional<TextId> track = std::exchange(m_world.request, std::nullopt)->change_to;
        if (track) {
            m_choices.track = *track;
            restart();
        } else {
            m_is_over = true;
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
    replay.mods = forReplay(m_mods, replay.track);
    replay.content = checksumOf(m_world.content);
    return replay;
}

void LocalRace::step(std::span<const RiderInput> inputs, std::vector<RideEvent>& events) {
    if (m_has_step) {
        keepStep();
        runScripts();
    }
    copyRace(m_world, m_before);
    m_inputs.assign(m_world.riders.slotCount(), {});
    for (std::size_t i = 0; i < std::min(inputs.size(), m_riders.size()); i++) {
        if (m_world.riders.find(m_riders[i]) != nullptr) {
            m_inputs[m_riders[i].index] = inputs[i];
        }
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
