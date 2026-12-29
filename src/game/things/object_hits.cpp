#include "game/things/object_hits.hpp"

#include <algorithm>

#include "game/cars/vehicle_hits.hpp"

std::vector<ObjectHit> ObjectHits::step(const World& world, std::span<const RideEvent> events) {
    constexpr float APART_SECONDS = 0.5f;  // that long without touching, and it is another hit
    const auto apart_steps = static_cast<std::uint32_t>(APART_SECONDS * static_cast<float>(world.rules.steps_per_second));
    std::erase_if(m_touching, [&](const Touching& touching) { return world.step - touching.last_step > apart_steps; });

    std::vector<ObjectHit> hits;
    for (const RideEvent& event : events) {
        const bool is_by_vehicle = event.kind == RideEventKind::VEHICLE_HIT_THING;
        const bool is_by_rider = event.kind == RideEventKind::HIT_OBJECT || event.kind == RideEventKind::RIDER_HIT_OBJECT || event.kind == RideEventKind::BLOW_ON_THING;
        if (!event.object || !(is_by_vehicle || is_by_rider)) {
            continue;
        }
        const float strength = is_by_vehicle ? event.strength * IMPULSE_PER_SPEED : event.strength;
        const ObjectHit hit = {event.object, is_by_vehicle ? RiderId() : event.rider, event.vehicle, strength, event.place};
        const auto is_same = [&](const ObjectHit& other) { return other.object == hit.object && other.rider == hit.rider && other.vehicle == hit.vehicle; };
        // A bike and its rider in the same step are one hit, the harder of the two.
        if (const auto told = std::ranges::find_if(hits, is_same); told != hits.end()) {
            *told = strength > told->strength ? hit : *told;
        }
        if (const auto known = std::ranges::find_if(m_touching, is_same, &Touching::hit); known != m_touching.end()) {
            known->last_step = world.step;
        } else {
            m_touching.push_back({hit, world.step});
            hits.push_back(hit);
        }
    }
    return hits;
}
