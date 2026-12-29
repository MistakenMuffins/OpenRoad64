#include "game/zones.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>

#include "game/world.hpp"

namespace {

bool isInside(const Zone& zone, const Vec3f& place) {
    const float x = place.x - zone.position.x, y = place.y - zone.position.y, z = place.z - zone.position.z;
    return x * x + y * y <= zone.radius * zone.radius && z >= 0 && z <= zone.height;
}

}  // namespace

std::optional<ZonePart> partInside(const Zone& zone, const Vec3f& from, const Vec3f& to) {
    ZonePart span;
    const Vec3f way = RR_vec3Sub(to, from), start = RR_vec3Sub(from, zone.position);
    // Between floor and top.
    if (way.z != 0) {
        const float floor = -start.z / way.z, top = (zone.height - start.z) / way.z;
        span = {std::max(span.from, std::min(floor, top)), std::min(span.to, std::max(floor, top))};
    } else if (start.z < 0 || start.z > zone.height) {
        return std::nullopt;
    }
    // In the circle: |start + way * t| = radius.
    const float a = way.x * way.x + way.y * way.y, b = start.x * way.x + start.y * way.y, c = start.x * start.x + start.y * start.y - zone.radius * zone.radius;
    if (a > 0) {
        const float under_root = b * b - a * c;
        if (under_root < 0) {
            return std::nullopt;
        }
        const float root = std::sqrt(under_root);
        span = {std::max(span.from, (-b - root) / a), std::min(span.to, (-b + root) / a)};
    } else if (c > 0) {
        return std::nullopt;
    }
    return span.from <= span.to ? std::optional(span) : std::nullopt;
}

void ZoneWatch::watch(const std::array<std::uint32_t, 3>& key, const Vec3f& place, const ZoneEvent& who, const std::vector<Seen>& zones, std::vector<ZoneEvent>& events) {
    // Farther than anybody rides in a step: he was put somewhere else, and wasn't anywhere between.
    constexpr float JUMP = 20;  // metres
    constexpr float LEAST_WAY = 0.01f;  // through a zone, in metres: less is only rounding at its edge
    const auto [entry, is_new] = m_known.try_emplace(key, Known{place, {}});
    Known& known = entry->second;
    known.last_round = m_round;
    const bool has_jumped = is_new || !(RR_vec3Distance(known.place, place) < JUMP);
    struct Timed {
        float when;
        ZoneEvent event;
    };
    std::vector<Timed> now;
    const auto note = [&](float when, const Seen& seen, bool enters) {
        ZoneEvent event = who;
        event.zone = seen.number;
        event.enters = enters;
        event.where = *seen.zone;
        now.push_back({when, event});
    };
    for (const Seen& seen : zones) {
        const Zone& zone = *seen.zone;
        const auto was = std::ranges::find(known.inside, seen.number);
        const bool was_inside = was != known.inside.end(), is_inside = isInside(zone, place);
        std::optional<ZonePart> part = has_jumped ? std::nullopt : partInside(zone, known.place, place);
        if (part && !was_inside && !is_inside && (part->to - part->from) * RR_vec3Distance(known.place, place) < LEAST_WAY) {
            part.reset();
        }
        if (!was_inside && (is_inside || part)) {
            note(part ? part->from : 1, seen, true);
        }
        if ((was_inside || part) && !is_inside) {
            note(part ? part->to : 0, seen, false);
        }
        if (is_inside && !was_inside) {
            known.inside.push_back(seen.number);
        } else if (!is_inside && was_inside) {
            known.inside.erase(was);
        }
    }
    std::ranges::stable_sort(now, {}, &Timed::when);
    std::ranges::transform(now, std::back_inserter(events), &Timed::event);
    known.place = place;
}

std::vector<ZoneEvent> ZoneWatch::step(const World& world, const std::vector<Zone>& zones, bool watches_all) {
    enum Kind : std::uint32_t { RIDER, VEHICLE, PERSON, OBJECT };
    std::vector<ZoneEvent> events;
    std::vector<Seen> seen;
    for (const Zone& zone : zones) {
        seen.push_back({static_cast<std::uint32_t>(seen.size()), &zone});
    }
    for (const ScriptZones::Entry& entry : world.script_zones.all) {
        seen.push_back({static_cast<std::uint32_t>(zones.size()) + entry.number, &entry.zone});
    }
    if (seen.empty()) {
        m_known.clear();
        return events;
    }
    m_round++;
    for (const auto [id, rider] : world.riders) {
        watch({RIDER, id.index, id.generation}, rider.body.body.pos, {.rider = id}, seen, events);
    }
    if (watches_all) {
        for (const auto [id, vehicle] : world.vehicles) {
            watch({VEHICLE, id.index, id.generation}, vehicle.body.pos, {.vehicle = id}, seen, events);
        }
        for (const auto [id, person] : world.people) {
            watch({PERSON, id.index, id.generation}, person.body.pos, {.person = id}, seen, events);
        }
        for (const auto [id, object] : world.objects) {
            watch({OBJECT, id.index, id.generation}, object.pos, {.object = id}, seen, events);
        }
    }
    std::erase_if(m_known, [&](const auto& entry) { return entry.second.last_round != m_round; });
    return events;
}
