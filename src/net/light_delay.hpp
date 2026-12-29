// The lights that an online guest sees. A mod may switch them on and off many times a second, and what the host tells comes unevenly:
// now nothing, then several steps at once. Shown as it comes, some flashes would be too short, some too long, and some missing.
//
// So lights are shown as they were some steps ago, always the same number of them: as many as the news were late at most lately. Each
// change then has its own step in the picture too. Nobody can see that lights come a little later, as they move nothing in the race.
#pragma once

#include <cstdint>
#include <deque>
#include <utility>
#include <vector>

#include "game/world.hpp"

class LightDelay {
public:
    // Another race, or the same one from another moment.
    void clear();
    // The host's World after each of its steps. `shown_step`: how far the shown one is ahead by then.
    void confirm(std::uint32_t step, const World& confirmed, std::uint32_t shown_step);
    // Once for each step of the shown World.
    void beginStep(std::uint32_t shown_step, int steps_per_second);
    // Gives the shown World its lights. Returns of which step they are.
    std::uint32_t show(World& shown, std::uint32_t shown_step) const;

private:
    struct RiderLights {
        bool is_on = false;
        LightRules rules;
        bool operator==(const RiderLights&) const = default;
    };
    // Of all there is, by the slots.
    struct Lights {
        std::uint32_t step = 0;  // from this one on
        RoadLights road;
        Signals signals;
        std::vector<std::pair<RiderId, RiderLights>> riders;
        std::vector<std::pair<VehicleId, LightRules>> vehicles;
        std::vector<std::pair<ObjectId, LightRules>> objects;
    };
    std::uint32_t shownAt(std::uint32_t shown_step) const;

    std::deque<Lights> m_lights;  // each differs from the one before
    std::uint32_t m_confirmed_step = 0;
    std::uint32_t m_behind = 0;   // steps that the shown lights are behind the shown World
    // To see whether fewer would do as well: how many too many they were, at least.
    std::uint32_t m_least_spare = 0;
    int m_steps_watched = 0;
};
