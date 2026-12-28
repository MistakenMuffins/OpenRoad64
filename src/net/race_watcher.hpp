// Whoever wants to know each step of a race once it is certain, such as a replay.
#pragma once

#include <span>

#include "game/physics/ride.hpp"
#include "game/world.hpp"
#include "world_parts.hpp"

class RaceWatcher {
public:
    virtual ~RaceWatcher() = default;
    virtual void raceBegins() = 0;
    // `changed`: what is no longer as the last step left it. With `is_other` it may be anything.
    virtual void beginStep(const World& before, std::span<const RiderInput> inputs, std::span<const PartKey> changed, bool is_other) = 0;
    virtual void endStep(std::span<const RideEvent> events) = 0;
};
