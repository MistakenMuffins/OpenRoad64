// What scripts hear of objects that are hit: by a bike, by its rider's body or by a vehicle. The race tells it in every step in which two
// touch; here it becomes one hit, as in cars/vehicle_hits.hpp.
#pragma once

#include <cstdint>
#include <span>
#include <vector>

#include "game/physics/ride.hpp"

struct ObjectHit {
    ObjectId object = {};
    RiderId rider = {};      // who hit it, or
    VehicleId vehicle = {};  // which vehicle
    float strength = 0;      // an impulse, as in VehicleHit
    Vec3f place = {};
};

// Only for whoever runs the scripts, once after each step.
class ObjectHits {
public:
    void startRace() { m_touching.clear(); }
    std::vector<ObjectHit> step(const World& world, std::span<const RideEvent> events);

private:
    // Two that touch, or did a moment ago.
    struct Touching {
        ObjectHit hit;
        std::uint32_t last_step = 0;
    };
    std::vector<Touching> m_touching;
};
