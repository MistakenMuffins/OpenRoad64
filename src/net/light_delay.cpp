#include "net/light_delay.hpp"

#include <algorithm>
#include <iterator>
#include <limits>

namespace {

constexpr int WATCHED_SECONDS = 30;  // how long news that were very late still count
constexpr std::uint32_t KEPT_SPARE = 1;
constexpr std::uint32_t MUCH = std::numeric_limits<std::uint32_t>::max();

// Null: it wasn't there then. Both the things and `known` are in the order of their slots, and `at` goes along with them.
template <typename Id, typename Value>
const Value* findNext(const std::vector<std::pair<Id, Value>>& known, std::size_t& at, Id id) {
    while (at < known.size() && known[at].first.index < id.index) {
        at++;
    }
    return at < known.size() && known[at].first == id ? &known[at].second : nullptr;
}

template <typename Thing>
void showOn(SlotList<Thing>& things, const std::vector<std::pair<Id<Thing>, LightRules>>& known) {
    std::size_t at = 0;
    for (auto [id, thing] : things) {
        if (const LightRules* const rules = findNext(known, at, id)) {
            thing.lights = *rules;
        }
    }
}

}  // namespace

void LightDelay::clear() { *this = {}; }

void LightDelay::confirm(std::uint32_t step, const World& confirmed, std::uint32_t shown_step) {
    const std::uint32_t late = shown_step > step ? shown_step - step : 0;
    m_confirmed_step = step;
    m_least_spare = late > m_behind || m_lights.empty() ? 0 : std::min(m_least_spare, m_behind - late);
    m_behind = std::max(m_behind, late);

    Lights now = {step, confirmed.road_lights, confirmed.signals, {}, {}, {}};
    for (const auto [id, rider] : confirmed.riders) {
        now.riders.push_back({id, {rider.has_lights, rider.lights}});
    }
    for (const auto [id, vehicle] : confirmed.vehicles) {
        now.vehicles.push_back({id, vehicle.lights});
    }
    for (const auto [id, object] : confirmed.objects) {
        now.objects.push_back({id, object.lights});
    }
    const auto is_same = [&](const Lights& last) {
        return last.road == now.road && last.signals == now.signals && last.riders == now.riders && last.vehicles == now.vehicles && last.objects == now.objects;
    };
    if (m_lights.empty() || !is_same(m_lights.back())) {
        m_lights.push_back(std::move(now));
    }
}

std::uint32_t LightDelay::shownAt(std::uint32_t shown_step) const { return shown_step > m_behind ? shown_step - m_behind : 0; }

void LightDelay::beginStep(std::uint32_t shown_step, int steps_per_second) {
    if (++m_steps_watched >= WATCHED_SECONDS * steps_per_second) {
        // This leaves out some steps once, so it isn't done for a single one, nor often.
        if (m_least_spare != MUCH && m_least_spare > KEPT_SPARE) {
            m_behind -= m_least_spare - KEPT_SPARE;
        }
        m_least_spare = MUCH;
        m_steps_watched = 0;
    }
    while (m_lights.size() > 1 && m_lights[1].step <= shownAt(shown_step)) {
        m_lights.pop_front();
    }
}

std::uint32_t LightDelay::show(World& shown, std::uint32_t shown_step) const {
    if (m_lights.empty()) {
        return shown_step;
    }
    const std::uint32_t step = std::clamp(shownAt(shown_step), m_lights.front().step, m_confirmed_step);
    const Lights& lights = *std::prev(std::ranges::upper_bound(m_lights, step, {}, &Lights::step));
    shown.road_lights = lights.road;
    shown.signals = lights.signals;
    std::size_t at = 0;
    for (auto [id, rider] : shown.riders) {
        if (const RiderLights* const known = findNext(lights.riders, at, id)) {
            rider.has_lights = known->is_on;
            rider.lights = known->rules;
        }
    }
    showOn(shown.vehicles, lights.vehicles);
    showOn(shown.objects, lights.objects);
    return step;
}
