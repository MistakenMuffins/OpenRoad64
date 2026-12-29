#include "standing_vehicles.hpp"

#include <algorithm>
#include <utility>

#include "game/race/near_cells.hpp"

void StandingVehicles::step(const World& world, const WorldMap& map, std::span<const ShownVehicle> before) {
    const TrackKind* const track = world.content.tracks.find(world.track);
    if (track == nullptr || !track->path || track->path->nodes.empty()) {
        clear();
        return;
    }
    findComing(world, *track->path, map);

    const bool goes_on = world.step == m_step + 1;  // else it is another part of the race: a replay jumps
    m_step_before = std::exchange(m_step, world.step);
    if (!goes_on) {
        m_left.clear();
    }
    m_left_before = m_left;
    if (!goes_on) {
        return;
    }
    const auto is_back = [&](const StandingVehicle& car) { return world.vehicles.find(car.was) != nullptr; };
    std::erase_if(m_left, is_back);  // online a guess can have been wrong
    const NearCells near(world, *track->path, map);
    for (const ShownVehicle& car : before) {
        // leaveFarTraffic() goes by where it would have been a step later than in the picture.
        const Vec3f next = RR_vec3Add(car.now.place, RR_vec3Scale(car.velocity, 2 * world.rules.stepSeconds()));
        if (car.leaves_when_far && world.vehicles.find(car.id) == nullptr && !near.has(next)) {
            m_left.push_back({car.now, car.object_kind, car.color, car.id});
        }
    }
}

void StandingVehicles::takeBack() {
    m_left = m_left_before;
    m_step = m_step_before;
}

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
