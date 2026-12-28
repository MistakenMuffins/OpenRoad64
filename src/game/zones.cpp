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

std::vector<ZoneEvent> ZoneWatch::step(const World& world, const std::vector<Zone>& zones) {
    // Farther than anybody rides in a step: he was put somewhere else, and wasn't anywhere between.
    constexpr float JUMP = 20;  // metres
    constexpr float LEAST_WAY = 0.01f;  // through a zone, in metres: less is only rounding at its edge
    std::vector<ZoneEvent> events;
    if (zones.empty()) {
        return events;
    }
    std::erase_if(m_riders, [&](const auto& known) { return world.riders.find(known.second.first) == nullptr; });
    for (const auto [id, rider] : world.riders) {
        const Vec3f place = rider.body.body.pos;
        const auto [entry, is_new] = m_riders.try_emplace(id.index, id, Known{place, {}});
        Known& known = entry->second.second;
        const bool has_jumped = is_new || !(RR_vec3Distance(known.place, place) < JUMP);
        struct Timed {
            float when;
            ZoneEvent event;
        };
        std::vector<Timed> now;
        for (std::uint32_t number = 0; number < zones.size(); number++) {
            const auto was = std::ranges::find(known.inside, number);
            const bool was_inside = was != known.inside.end(), is_inside = isInside(zones[number], place);
            std::optional<ZonePart> part = has_jumped ? std::nullopt : partInside(zones[number], known.place, place);
            if (part && !was_inside && !is_inside && (part->to - part->from) * RR_vec3Distance(known.place, place) < LEAST_WAY) {
                part.reset();
            }
            if (!was_inside && (is_inside || part)) {
                now.push_back({part ? part->from : 1, {number, id, true}});
            }
            if ((was_inside || part) && !is_inside) {
                now.push_back({part ? part->to : 0, {number, id, false}});
            }
            if (is_inside && !was_inside) {
                known.inside.push_back(number);
            } else if (!is_inside && was_inside) {
                known.inside.erase(was);
            }
        }
        std::ranges::stable_sort(now, {}, &Timed::when);
        std::ranges::transform(now, std::back_inserter(events), &Timed::event);
        known.place = place;
    }
    return events;
}
