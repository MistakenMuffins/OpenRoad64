#include "race_driver.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <string>

#include "core/lang.hpp"
#include "debug/log.hpp"
#include "game/race/race_content.hpp"
#include "game/race/race_step.hpp"
#include "race_view/figures.hpp"

LocalRace::LocalRace(const Assets& assets, const RaceChoices& choices, const OriginalBugs& bugs, std::optional<std::uint32_t> seed)
    : m_assets(assets), m_choices(choices), m_seed(seed) {
    m_world.content = raceContent(assets);
    setBugs(bugs);
    restart();
}

void LocalRace::restart() {
    std::vector<NewRider> riders;
    for (int i = 0; i < m_choices.player_count; i++) {
        const PlayerChoice& choice = m_choices.players[i];
        const BikeKind* const bike = m_world.content.bikes.find(choice.bike);
        const bool is_cruiser = bike != nullptr && bike->tuning.is_cruiser;
        riders.push_back({langText("race.player", {{"n", std::to_string(i + 1)}}), choice.bike, RiderControl::PLAYER,
                          originalFigure(choice.rider + (is_cruiser ? RIDER_CHOICES : 0))});
    }
    m_world.rules.mode = m_choices.mode;
    m_world.rules.steps_per_second = m_choices.physics.steps_per_second;
    m_world.rules.has_n64_jumps = m_choices.physics.has_n64_jumps;
    m_world.rules.handling = m_choices.handling;
    m_world.random.seed = m_seed.value_or(static_cast<std::uint32_t>(SDL_GetPerformanceCounter()));
    m_riders.clear();
    if (!startRace(m_world, m_choices.track, riders)) {
        LOG_ERROR("race", "can't start on {}", m_choices.track.text());
        return;
    }
    for (const auto [id, rider] : m_world.riders) {
        m_riders.push_back(id);
    }
    LOG_INFO("race", "{} with {} players, {} steps a second{}{}", m_choices.track.text(), m_riders.size(), m_choices.physics.steps_per_second,
             m_choices.physics.has_n64_jumps ? ", N64 jumps" : "", m_choices.handling == Handling::QUICK ? ", quick handling" : "");
}

void LocalRace::step(std::span<const RiderInput> inputs, std::vector<RideEvent>& events) {
    m_inputs.assign(m_world.riders.size(), {});
    for (std::size_t i = 0; i < std::min(inputs.size(), m_riders.size()); i++) {
        m_inputs[m_riders[i].index] = inputs[i];
    }
    stepRace(m_world, m_assets.world, m_inputs, events);
}

void LocalRace::setBugs(const OriginalBugs& bugs) { m_world.bugs = bugs.only(BugScope::IN_RACE); }
