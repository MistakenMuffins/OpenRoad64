#include "standing_vehicles.hpp"

#include <algorithm>

#include "game/race/near_cells.hpp"

void StandingVehicles::step(const World& world, const WorldMap& map, std::span<const ShownVehicle> before) {
    const TrackKind* const track = world.content.tracks.find(world.track);
    if (track == nullptr || !track->path || track->path->nodes.empty()) {
        clear();
        return;
    }
    findComing(world, *track->path, map);

    // Those that are on the road again, or haven't been yet: a replay went back, or online a guess was wrong.
    m_left_before = m_left;
    const auto has_come = [&](VehicleId id) { return static_cast<int>(id.generation) <= world.race.vehicles_spawned; };  // see putNumbered()
    std::erase_if(m_left, [&](const StandingVehicle& car) { return !has_come(car.was) || world.vehicles.find(car.was) != nullptr; });
    const NearCells near(world, *track->path, map);
    for (const ShownVehicle& car : before) {
        // leaveFarTraffic() went by where it would have been now: between one and three steps further than a step ago in the picture.
        const auto is_near = [&](float steps) { return near.has(RR_vec3Add(car.now.place, RR_vec3Scale(car.velocity, steps * world.rules.stepSeconds()))); };
        if (car.leaves_when_far && has_come(car.id) && world.vehicles.find(car.id) == nullptr && !(is_near(1) && is_near(3))) {
            m_left.push_back({car.now, car.object_kind, car.color, car.id});
        }
    }
}

void StandingVehicles::takeBack() { m_left = m_left_before; }

void StandingVehicles::findComing(const World& world, const TrackPath& path, const WorldMap& map) {
    const VehiclePlan plan = vehiclePlan(world, path);
    const auto from_here = std::ranges::find(m_plan.begin() + static_cast<std::ptrdiff_t>(m_place), m_plan.end(), plan, &PlannedVehicle::plan);
    const auto found = from_here != m_plan.end() ? from_here : std::ranges::find(m_plan, plan, &PlannedVehicle::plan);
    m_place = static_cast<std::size_t>(found - m_plan.begin());
    if (m_place == m_plan.size()) {
        m_place = 0;
        m_plan = plannedVehicles(world, path, map);
        m_coming.clear();
        m_firsts.clear();
        for (const PlannedVehicle& planned : m_plan) {
            m_firsts.push_back(m_coming.size());
            if (planned.car) {
                m_coming.push_back({{planned.car->body.pos, planned.car->body.quat}, planned.car->object_kind, planned.car->obj[0].color, {}});
            }
        }
    }
    m_next = m_firsts.empty() ? 0 : m_firsts[m_place];
}

void StandingVehicles::look(std::span<const Vec3f> eyes) {
    constexpr float COMES_BACK = 0.8f;  // of the way from which it was last seen driving
    std::erase_if(m_left, [&](StandingVehicle& car) {
        float nearest = NO_GAP;
        for (const Vec3f& eye : eyes) {
            nearest = std::min(nearest, RR_vec3Distance(eye, car.place.place));
        }
        car.left_at = car.left_at < 0 ? nearest : car.left_at;
        return nearest < car.left_at * COMES_BACK;
    });
}
