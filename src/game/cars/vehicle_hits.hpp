// What scripts hear of vehicles that are hit: by a bike, by its rider's body or by another vehicle. The race tells it in every step in
// which two touch; here it becomes one hit.
#pragma once

#include <cstdint>
#include <span>
#include <vector>

#include "game/physics/ride.hpp"

// The strength of a vehicle's crash is metres a second. Scripts hear it on the scale of all the others, impulses: so much a bike feels that
// loses as much speed (measured, with its rider).
constexpr float IMPULSE_PER_SPEED = 220;

struct VehicleHit {
    RideEventKind kind = RideEventKind::HIT_VEHICLE;
    VehicleId vehicle = {};
    RiderId rider = {};            // who hit it, or
    VehicleId other_vehicle = {};  // which one
    float strength = 0;            // an impulse, as in RideEvent for a bike that hits something
    Vec3f place = {};
};

// Whether an event of this kind is about a vehicle that is hit.
bool isVehicleHit(RideEventKind kind);

// Only for whoever runs the scripts, once after each step.
class VehicleHits {
public:
    void startRace() { m_touching.clear(); }
    // The new ones. Of two vehicles there are two, one for each of them.
    std::vector<VehicleHit> step(const World& world, std::span<const RideEvent> events);

private:
    // Two that touch, or did a moment ago.
    struct Touching {
        VehicleHit hit;  // who they are
        std::uint32_t last_step = 0, told_step = 0;
        float strongest = 0;
    };
    std::vector<Touching> m_touching;
};
