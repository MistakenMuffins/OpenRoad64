#include "skid_marks.hpp"

#include <algorithm>

void SkidMarks::step(std::span<const ShownRider> riders, std::span<const ShownVehicle> vehicles) {
    m_step++;
    m_trails_before = m_trails;
    for (const ShownRider& rider : riders) {
        Trails& trails = m_trails.of_riders[rider.id.index];
        if (rider.jumped) {
            trails = {};
            continue;
        }
        step(trails[0], rider.before.rear, rider.now.rear, true);
        step(trails[1], rider.before.front, rider.now.front, false);
    }
    // As wide as those of a bike's rear wheel.
    for (const ShownVehicle& vehicle : vehicles) {
        if (!vehicle.has_tracks || vehicle.jumped) {
            m_trails.of_vehicles.erase(vehicle.id.index);
            continue;
        }
        auto& trails = m_trails.of_vehicles[vehicle.id.index];
        for (std::size_t i = 0; i < trails.size(); i++) {
            step(trails[i], vehicle.wheels_before[i], vehicle.wheels[i], true);
        }
    }
}

void SkidMarks::takeBack() {
    while (!m_marks.empty() && m_marks.back().step == m_step) {
        m_marks.pop_back();
    }
    m_trails = m_trails_before;
    m_step--;
}

void SkidMarks::step(Trail& trail, const WheelTrack& before, const WheelTrack& wheel, bool is_rear) {
    constexpr float FROM_MARK_TO_MARK = 0.72f;
    if (!wheel.leaves_mark) {
        trail.goes_on = false;
        return;
    }
    const bool is_first = !trail.goes_on;
    if (is_first) {
        trail = {true, before.place};
    }
    // A step can be shorter than a mark: then the next one comes a step or two later.
    Vec3f along = RR_vec3Sub(wheel.place, trail.last);
    float way = RR_vec3Normalize(along);
    if (way < FROM_MARK_TO_MARK && !is_first) {
        return;
    }
    // Flat on the ground, along the way that the wheel went.
    Axes axes;
    axes.z = wheel.normal;
    axes.y = RR_vec3Cross(wheel.normal, along);
    RR_vec3Normalize(axes.y);
    axes.x = RR_vec3Cross(axes.y, wheel.normal);
    RR_vec3Normalize(axes.x);
    const Quat rotation = RR_eulerToQuat(RR_axesToEuler(axes));
    const float wheel_way = RR_vec3Distance(before.place, wheel.place);
    const auto part_at = [&](float way_left) { return wheel_way > 0 ? std::clamp(1 - way_left / wheel_way, 0.0f, 1.0f) : 0; };
    if (is_first) {
        m_marks.push_back({trail.last, rotation, is_rear, m_step, 0});
    }
    for (; way >= FROM_MARK_TO_MARK; way -= FROM_MARK_TO_MARK) {
        trail.last = RR_vec3Add(trail.last, RR_vec3Scale(along, FROM_MARK_TO_MARK));
        m_marks.push_back({trail.last, rotation, is_rear, m_step, part_at(way - FROM_MARK_TO_MARK)});
    }
    while (m_marks.size() > MOST) {
        m_marks.pop_front();
    }
}

void SkidMarks::clear() {
    m_marks.clear();
    m_trails = {};
    m_trails_before = {};
}
