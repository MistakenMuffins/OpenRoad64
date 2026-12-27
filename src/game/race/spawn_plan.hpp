// What comes along the track during a race: vehicles, people, the police, things to pick up. From the decomp's
// src/race/event.c and RR_raceStart in race_setup.c.
#pragma once

#include <algorithm>
#include <vector>

#include "core/slot_list.hpp"
#include "game/core/random.hpp"
#include "game/race/standing.hpp"

// No limits of the game's design. They stop a bad packet from filling the memory.
constexpr std::uint32_t MAX_ON_ROAD = 10000;  // vehicles, and people
constexpr float MAX_PER_KM = 1000;

// Spreads that many evenly over the track. Takes a random number, unless there are none.
inline SpawnPlan spreadOver(float path_length, unsigned count, float first, float spread, Random& random) {
    if (count == 0) {
        return {};
    }
    return {.step = path_length / static_cast<float>(count + 1), .next = RR_randF(random, spread) + first};
}

// Calls `spawn` for each that is due. If three are due at once, those between are left out.
template <class Spawn>
void RR_eventRepeat(SpawnPlan& plan, float now, Spawn spawn) {
    constexpr int MOST_AT_ONCE = 3;
    for (int calls = 1; plan.next < now; calls++) {
        spawn();
        plan.next = calls == MOST_AT_ONCE ? now + plan.step : plan.next + plan.step;
    }
}

// For what comes in this way, and has its `number` in the race. The slot of an ID counts for nothing in the race, but every
// PC has to give the same one, also a PC that joined later: so the first free slot, and as the generation the number, which
// never comes again.
template <class T>
Id<T> putNumbered(SlotList<T>& list, const T& thing) {
    std::uint32_t slot = 0;
    while (list.idAt(slot)) {
        slot++;
    }
    const Id<T> id = {slot, static_cast<std::uint32_t>(thing.number) + 1};
    list.put(id, thing);
    return id;
}

// Oldest first: the order in which they move and collide. The numbers of the slots say nothing about that.
template <class T>
std::vector<Id<T>> byAge(const SlotList<T>& list) {
    std::vector<Id<T>> all;
    all.reserve(list.size());
    for (const auto [id, thing] : list) {
        all.push_back(id);
    }
    std::ranges::sort(all, {}, [&](Id<T> id) { return list.find(id)->number; });
    return all;
}
