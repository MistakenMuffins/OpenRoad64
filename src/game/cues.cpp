#include "cues.hpp"

#include <algorithm>
#include <utility>

#include "world.hpp"

std::uint32_t addCue(Cues& cues, Cue cue, std::uint32_t step) {
    if (cues.all.size() >= MOST_CUES) {
        return 0;
    }
    cue.number = ++cues.last_number;
    cue.start_step = step;
    cues.all.push_back(std::move(cue));
    return cues.last_number;
}

Cue* findCue(Cues& cues, std::uint32_t number) {
    const auto found = std::ranges::lower_bound(cues.all, number, {}, &Cue::number);
    return found != cues.all.end() && found->number == number ? &*found : nullptr;
}

void stopCue(Cues& cues, std::uint32_t number, std::uint32_t step) {
    std::erase_if(cues.all, [number](const Cue& cue) { return cue.number == number; });
    const bool is_known = number != 0 && number <= cues.last_number;
    if (is_known && cues.stopped.size() < MOST_CUES && std::ranges::find(cues.stopped, number, &StoppedCue::number) == cues.stopped.end()) {
        cues.stopped.push_back({number, step});
    }
}

void stepCues(World& world) {
    const auto steps = static_cast<std::uint32_t>(CUE_SECONDS * static_cast<float>(world.rules.steps_per_second));
    std::erase_if(world.cues.stopped, [&](const StoppedCue& stopped) { return world.step - stopped.step > steps; });
    std::erase_if(world.cues.all, [&](const Cue& cue) {
        return (!cue.lasts && world.step - cue.start_step > steps) || (cue.rider && world.riders.find(cue.rider) == nullptr) ||
               (cue.vehicle && world.vehicles.find(cue.vehicle) == nullptr) || (cue.object && world.objects.find(cue.object) == nullptr);
    });
}
