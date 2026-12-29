// The setting "Always show cars": the vehicles that the race has not put on the road yet, and those that it has taken off it again. They
// stand still, and are only there in the picture: nobody can hit them, and the race knows nothing of it.
#pragma once

#include <span>
#include <vector>

#include "game/traffic/spawn.hpp"
#include "shown_things.hpp"

struct StandingVehicle {
    ThingPlace place;  // as ShownVehicle's
    int object_kind = 0;
    std::array<std::uint8_t, 3> color{};
    VehicleId was;          // of one that has left
    float left_at = -1;     // how far from the nearest camera that was; below 0: not known yet
};

class StandingVehicles {
public:
    // After each step of the race. `before`: the race's vehicles a step ago.
    void step(const World& world, const WorldMap& map, std::span<const ShownVehicle> before);
    void takeBack();  // the last step
    void clear() { *this = {}; }
    // Before each picture. The race puts nothing back where a car has left, so whoever comes near again finds the road empty.
    void look(std::span<const Vec3f> eyes);

    // Those that still come, the next one first, and those that have left.
    std::span<const StandingVehicle> coming() const { return std::span(m_coming).subspan(m_next); }
    std::span<const StandingVehicle> left() const { return m_left; }

private:
    void findComing(const World& world, const TrackPath& path, const WorldMap& map);

    std::vector<PlannedVehicle> m_plan;     // as it was last made
    std::vector<StandingVehicle> m_coming;  // of m_plan, those with a car
    std::vector<std::size_t> m_firsts;      // for each of m_plan, the first of m_coming from there on
    std::size_t m_place = 0;                // where the race is in m_plan
    std::size_t m_next = 0;                 // and in m_coming
    std::vector<StandingVehicle> m_left, m_left_before;
    std::uint32_t m_step = 0, m_step_before = 0;
};
