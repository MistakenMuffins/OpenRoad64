#include "skid_marks.hpp"

#include <algorithm>
#include <cmath>

namespace {

struct Wanted {
    bool rear = false, front = false;
};

// Which wheels of a rider or a vehicle mods want marks of.
template <typename Thing>
Wanted wantedOf(const Cues& cues, Id<Thing> Cue::*whose, Id<Thing> id) {
    Wanted wanted;
    for (const Cue& cue : cues.all) {
        if (cue.kind == CueKind::TIRE_MARK && cue.lasts && cue.*whose == id) {
            wanted.rear = wanted.rear || cue.on_rear;
            wanted.front = wanted.front || cue.on_front;
        }
    }
    return wanted;
}

WheelTrack marked(WheelTrack wheel, bool is_wanted) {
    wheel.leaves_mark = wheel.leaves_mark || (is_wanted && wheel.is_down);
    return wheel;
}

// Flat on the ground, along that way.
Quat flatOn(const Vec3f& normal, const Vec3f& along) {
    Axes axes;
    axes.z = normal;
    axes.y = RR_vec3Cross(normal, along);
    RR_vec3Normalize(axes.y);
    axes.x = RR_vec3Cross(axes.y, normal);
    RR_vec3Normalize(axes.x);
    return RR_eulerToQuat(RR_axesToEuler(axes));
}

}  // namespace

void SkidMarks::step(std::span<const ShownRider> riders, std::span<const ShownVehicle> vehicles, const Cues& cues) {
    m_step++;
    m_trails_before = m_trails;
    for (const ShownRider& rider : riders) {
        Trails& trails = m_trails.of_riders[rider.id.index];
        if (rider.jumped) {
            trails = {};
            continue;
        }
        const Wanted wanted = wantedOf(cues, &Cue::rider, rider.id);
        step(trails[0], rider.before.rear, marked(rider.now.rear, wanted.rear), true);
        step(trails[1], rider.before.front, marked(rider.now.front, wanted.front), false);
    }
    // As wide as those of a bike's rear wheel.
    for (const ShownVehicle& vehicle : vehicles) {
        if (!vehicle.has_tracks || vehicle.jumped) {
            m_trails.of_vehicles.erase(vehicle.id.index);
            continue;
        }
        auto& trails = m_trails.of_vehicles[vehicle.id.index];
        const Wanted wanted = wantedOf(cues, &Cue::vehicle, vehicle.id);
        for (std::size_t i = 0; i < trails.size(); i++) {
            step(trails[i], vehicle.wheels_before[i], marked(vehicle.wheels[i], i < 2 ? wanted.rear : wanted.front), true);
        }
    }
}

void SkidMarks::addPlaced(const Cues& cues, const Ground& ground) {
    for (const Cue& cue : cues.all) {
        if (cue.kind != CueKind::TIRE_MARK || !cue.has_place || cue.number <= m_last_cue) {
            continue;
        }
        constexpr float FROM_ABOVE = 1;  // metres: a place that is a little too low is still on this ground, and not on the one below
        GroundPoint point;
        point.x = cue.place.x * GROUND_UNITS_PER_METRE;
        point.y = cue.place.y * GROUND_UNITS_PER_METRE;
        point.z = (cue.place.z + FROM_ABOVE) * GROUND_UNITS_PER_METRE;
        RR_objInit(point);
        if (!RR_objUpdateGround(ground, point) || point.now.surface == Surface::WATER) {
            continue;
        }
        const Vec3f along = {std::cos(cue.heading), std::sin(cue.heading), 0};
        m_placed.push_back({{cue.place.x, cue.place.y, point.z / GROUND_UNITS_PER_METRE}, flatOn(point.now.normal, along), cue.on_rear, 0, 0, cue.size});
        if (m_placed.size() > MOST) {
            m_placed.pop_front();
        }
    }
    m_last_cue = cues.last_number;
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
    const Quat rotation = flatOn(wheel.normal, along);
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
    m_placed.clear();
    m_last_cue = 0;
    m_trails = {};
    m_trails_before = {};
}
