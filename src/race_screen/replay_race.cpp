#include "replay_race.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <utility>

#include "core/lang.hpp"
#include "debug/log.hpp"
#include "game/race/race_content.hpp"
#include "game/race/race_step.hpp"

ReplayRace::ReplayRace(const Assets& assets, std::shared_ptr<const Replay> replay, ReplayPart part, std::function<bool(Uint64)> goes_on)
    : m_assets(assets), m_replay(std::move(replay)), m_part(part), m_goes_on(std::move(goes_on)), m_clips(part == ReplayPart::CRASHES ? highlightsOf(*m_replay) : std::vector<Highlight>()) {}

std::unique_ptr<ReplayRace> ReplayRace::open(const Assets& assets, std::shared_ptr<const Replay> replay, ReplayPart part, std::function<bool(Uint64)> goes_on, std::string& problem) {
    std::unique_ptr<ReplayRace> race(new ReplayRace(assets, std::move(replay), part, std::move(goes_on)));
    if (!race->load(problem)) {
        return nullptr;
    }
    return race;
}

bool ReplayRace::load(std::string& problem) {
    m_world.content = raceContent(m_assets);
    if (!m_replay->mods.empty()) {
        m_scripts = makeLuaScripts();
        std::string error;
        if (!m_scripts->load(m_replay->mods, m_world, error)) {
            LOG_WARNING("replay", "its mods don't load: {}", error);
            problem = langText("replay.cant_show");
            return false;
        }
    }
    if (checksumOf(m_world.content) != m_replay->content) {
        problem = langText("replay.other_content");
        return false;
    }
    if (showsCrashes() && m_clips.empty()) {
        problem = langText("replay.no_crashes");
        return false;
    }
    if (!m_replay->own_riders.empty()) {
        m_watched = m_replay->own_riders.front();
    }
    if (showsCrashes()) {
        m_watched = m_clips.front().rider;
    }
    jump(showsCrashes() ? m_clips.front().first : 0);
    if (m_is_over) {
        problem = langText("replay.cant_show");
        return false;
    }
    if (watched() == nullptr) {
        watchNext(1);
    }
    return true;
}

// --- Moving on ---

bool ReplayRace::begin(const ReplayStep& step) {
    if (beginReplayStep(m_world, m_assets.world, step)) {
        return true;
    }
    LOG_WARNING("replay", "step {} makes no sense", m_next);
    m_is_over = true;
    return false;
}

void ReplayRace::jump(std::uint32_t step) {
    const std::uint32_t wanted = std::min(step, stepCount() - 1);
    m_next = wanted;
    while (m_next > 0 && !m_replay->steps[m_next].is_whole) {
        m_next--;
    }
    std::vector<RideEvent> unseen;
    for (; m_next < wanted; m_next++) {
        if (!begin(m_replay->steps[m_next])) {
            return;
        }
        unseen.clear();
        stepRace(m_world, m_assets.world, m_replay->steps[m_next].inputs, unseen);
    }
    // So that there is a race to look at before the next step.
    if (begin(m_replay->steps[m_next])) {
        m_jumps++;
    }
}

void ReplayRace::step(std::span<const RiderInput>, std::vector<RideEvent>& events) {
    if (m_is_over) {
        return;
    }
    if (m_next >= stepCount()) {
        m_is_paused = true;
        return;
    }
    const ReplayStep& step = m_replay->steps[m_next];
    if (!begin(step)) {
        return;
    }
    stepRace(m_world, m_assets.world, step.inputs, events);
    m_next++;
}

void ReplayRace::update(Uint64 now_ns) {
    if (m_goes_on && !m_goes_on(now_ns)) {
        m_is_over = true;
    } else if (m_wanted) {
        jump(static_cast<std::uint32_t>(std::lround(*std::exchange(m_wanted, std::nullopt) * rate())));
    } else if (showsCrashes() && m_next > m_clips[m_clip].last) {
        nextCrash();
    } else if (!showsCrashes() && m_next >= stepCount()) {
        m_is_paused = true;
    }
    if (const Rider* const rider = watched(); rider == nullptr || !rider->is_active) {
        watchNext(1);  // he has left the online game, or he was police and isn't there any more
    }
}

double ReplayRace::stepSeconds() const {
    constexpr double SLOW = 0.3;
    const double usual = static_cast<double>(m_world.realStepSeconds());
    if (!showsCrashes()) {
        return usual / static_cast<double>(speed());
    }
    const Highlight& clip = m_clips[m_clip];
    return m_next >= clip.slow_first && m_next <= clip.slow_last ? usual / SLOW : usual;
}

// --- What the viewer does ---

void ReplayRace::pause(bool is_paused) {
    if (!is_paused && m_next >= stepCount()) {
        goTo(0);
    }
    m_is_paused = is_paused;
}

void ReplayRace::changeSpeed(int direction) { m_speed = std::clamp(m_speed + direction, 0, static_cast<int>(std::size(SPEEDS)) - 1); }

void ReplayRace::goTo(float seconds) { m_wanted = std::clamp(seconds, 0.0f, length()); }

void ReplayRace::watchNext(int direction) {
    std::vector<RiderId> riders;
    for (const auto [id, rider] : m_world.riders) {
        if (rider.is_active) {  // police who haven't been called wait out of sight, perhaps under the ground
            riders.push_back(id);
        }
    }
    if (riders.empty()) {
        return;
    }
    const auto count = std::ssize(riders);
    const auto now = std::ranges::find(riders, m_watched) - riders.begin();
    m_watched = riders[static_cast<std::size_t>(now == count ? 0 : (now + direction + count) % count)];
}

void ReplayRace::nextCrash() {
    if (m_clip + 1 >= m_clips.size()) {
        m_is_over = true;
        return;
    }
    m_clip++;
    m_watched = m_clips[m_clip].rider;
    jump(m_clips[m_clip].first);
}
