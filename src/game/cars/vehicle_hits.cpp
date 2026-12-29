#include "game/cars/vehicle_hits.hpp"

#include <algorithm>
#include <utility>

#include "game/physics/collisions.hpp"

namespace {

// Each of these has the vehicle that is hit in `vehicle`, and who hit it in `rider` or `other_vehicle`. ROADKILL isn't here: the same
// touch is a RIDER_HIT_VEHICLE already.
constexpr RideEventKind HITS[] = {
    RideEventKind::HIT_VEHICLE,
    RideEventKind::RIDER_HIT_VEHICLE,
    RideEventKind::VEHICLES_CRASH,
    RideEventKind::BLOW_ON_THING,  // unless it was a wall or something else that stands there
};

// The strength of a crash between two vehicles is metres a second. Scripts hear it on the scale of all the others, impulses: so much a
// bike feels that loses as much speed (measured, with its rider).
constexpr float IMPULSE_PER_SPEED = 220;

bool isSamePair(const VehicleHit& a, const VehicleHit& b) { return a.vehicle == b.vehicle && a.rider == b.rider && a.other_vehicle == b.other_vehicle; }

}  // namespace

bool isVehicleHit(RideEventKind kind) { return std::ranges::find(HITS, kind) != std::end(HITS); }

std::vector<VehicleHit> VehicleHits::step(const World& world, std::span<const RideEvent> events) {
    constexpr float APART_SECONDS = 0.5f;  // that long without touching, and it is another hit
    constexpr float MUCH_HARDER = 2;       // times the hardest so far: somebody who leans on it now rams it
    const auto apart_steps = static_cast<std::uint32_t>(APART_SECONDS * static_cast<float>(world.rules.steps_per_second));
    std::erase_if(m_touching, [&](const Touching& touching) { return world.step - touching.last_step > apart_steps; });

    std::vector<VehicleHit> hits;
    const auto note = [&](const VehicleHit& hit) {
        const auto known = std::ranges::find_if(m_touching, [&](const Touching& touching) { return isSamePair(touching.hit, hit); });
        const bool is_new = known == m_touching.end();
        Touching& touching = is_new ? m_touching.emplace_back(Touching{.hit = hit}) : *known;
        touching.last_step = world.step;
        const bool is_harder = hit.strength > touching.strongest;
        const bool is_rammed = hit.strength > HARD_HIT && hit.strength > MUCH_HARDER * touching.strongest && world.step - touching.told_step > apart_steps;
        touching.strongest = std::max(touching.strongest, hit.strength);
        // A bike and its rider in the same step are one hit, the harder of the two.
        const auto told = std::ranges::find_if(hits, [&](const VehicleHit& other) { return isSamePair(other, hit); });
        if (told != hits.end()) {
            *told = is_harder ? hit : *told;
        } else if (is_new || is_rammed) {
            touching.told_step = world.step;
            hits.push_back(hit);
        }
    };
    for (const RideEvent& event : events) {
        if (!isVehicleHit(event.kind) || !event.vehicle) {
            continue;
        }
        const float strength = event.kind == RideEventKind::VEHICLES_CRASH ? event.strength * IMPULSE_PER_SPEED : event.strength;
        const VehicleHit hit = {event.kind, event.vehicle, event.other_vehicle ? RiderId() : event.rider, event.other_vehicle, strength, event.place};
        note(hit);
        if (event.other_vehicle) {
            VehicleHit other = hit;
            std::swap(other.vehicle, other.other_vehicle);
            note(other);
        }
    }
    return hits;
}
