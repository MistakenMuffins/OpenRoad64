#include "scenery_hits.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <set>
#include <utility>

#include "game/core/numbers.hpp"
#include "game/physics/collisions.hpp"
#include "game/race/rules.hpp"

namespace {

constexpr float APART = 2;  // seconds

bool isOffRoad(const World& world, const Rider& rider) {
    const PathNode& node = world.content.tracks.find(world.track)->path->nodes[static_cast<std::size_t>(rider.path.node)];
    return rider.path.off_since >= 0 || rider.path.road_offset > roadWidth(node.right_width) || rider.path.road_offset < -roadWidth(node.left_width);
}

}  // namespace

SceneryHits::SceneryHits(OriginalRace& race) : m_race(race) {
    Cpu& cpu = race.console().cpu;
    for (const bool is_box : {false, true}) {
        const u32 function = race.memory().global(is_box ? "RR_bikeHitBox" : "RR_bikeHitPost");
        cpu.setWrapper(function, [this, function, is_box] { noteTouch(function, is_box); });
    }
    cpu.setProbe(race.memory().global("RR_cpuAvoidTraffic"), [this, &cpu] {
        const u32 racer = cpu.arg(0);
        const u32 state = cpu.read32(racer + at::Racer::cpu.offset);
        const auto at = [&](const auto& member) { return cpu.readFloat(state + member.offset); };
        m_wishes[m_race.memory().riderAt(racer).index] = {std::bit_cast<float>(cpu.arg(2)), at(at::CpuState::cruise_offset), at(at::CpuState::left_edge),
                                                          at(at::CpuState::right_edge)};
    });
}

// Which thing it is: a post's place is given, a box only by the two lower corners of its front.
void SceneryHits::noteTouch(u32 function, bool is_box) {
    GameMemory& memory = m_race.memory();
    Cpu& cpu = m_race.console().cpu;
    const RiderId rider = memory.riderOfBike(cpu.arg(0));
    const auto pointAt = [&](u32 address) { return Vec2f{cpu.readFloat(address), cpu.readFloat(address + 4)}; };
    const Vec2f a = pointAt(cpu.arg(1));
    const Vec2f b = is_box ? pointAt(cpu.arg(2)) : a;
    m_race.console().runWrapped(function);
    const float impulse = std::bit_cast<float>(cpu.regs.fpr[0]);
    if (rider && impulse > 0) {
        m_original.push_back({.rider = rider, .place = {(a.x + b.x) / 2, (a.y + b.y) / 2}, .is_box = is_box, .impulse = impulse});
    }
}

HitReason SceneryHits::reasonFor(const World& world, const Rider& rider, const Touched& touched) const {
    constexpr int FIRST_TRUCK = 255, LAST_TRUCK = 257;
    if (touched.is_placed) {
        return HitReason::RACE_SIGN;
    }
    if (touched.kind >= FIRST_TRUCK && touched.kind <= LAST_TRUCK) {
        return HitReason::TRUCK;
    }
    const TrackPath& path = *world.content.tracks.find(world.track)->path;
    const auto is_this = [&](const Obstacle& obstacle) { return obstacle.pos.x == touched.place.x && obstacle.pos.y == touched.place.y; };
    if (std::ranges::any_of(path.found_obstacles, is_this)) {
        if (rider.info.lap > 0) {
            return HitReason::LATER_ROUND;
        }
        return std::ranges::any_of(world.race.obstacles, is_this) ? HitReason::KNOWN : HitReason::FORGOTTEN;
    }
    // As RR_obstaclesBuild, but with all of the band.
    Vec2f dir = RR_bezier2Normal(path.nodeCurve(rider.info.node), 0);
    Vec2f out;
    int node = std::max(rider.info.node - 2, 0);
    float dist = 0, t = 0;
    if (RR_pathNodesCrossFar(path, touched.place, node, dist, t, out, dir)) {
        const PathNode& at = path.nodes[static_cast<std::size_t>(node)];
        if (dist + touched.radius > -(roadWidth(at.left_width) + innerShoulder(at.left_shoulder)) &&
            dist - touched.radius < roadWidth(at.right_width) + innerShoulder(at.right_shoulder)) {
            return HitReason::LONG_PATH;
        }
    }
    return HitReason::BESIDE_ROAD;
}

bool SceneryHits::addStep(const World& before, const std::vector<RideEvent>& ours, float seconds) {
    // What is ours, in the order in which it came, against the original's. Walls aren't things: theirs are left out by the place.
    const WorldMap& map = m_race.memory().game().map;
    const auto identify = [&](Touched& touched) {
        float best = 0.05f;  // a box's front is half its depth away from its middle
        const auto look_at = [&](int kind, const Vec3f& position, float radius, bool is_placed) {
            const ObjectKind& known = map.object_kinds[static_cast<std::size_t>(kind)];
            if (known.is_box != touched.is_box) {
                return;
            }
            const float depth = known.is_box ? static_cast<float>(known.depth_cm) * 0.005f : 0;
            const float error = std::fabs(RR_vec2Distance(RR_vec3ToVec2(position), touched.place) - depth);
            if (error < best) {
                best = error;
                touched.found = {kind, RR_vec3ToVec2(position), radius, is_placed};
            }
        };
        touched.found.reset();
        for (const PlacedObject& object : before.placed_objects) {
            look_at(object.kind, object.position, 0, true);
        }
        const auto column = [&](float metres) {
            return static_cast<int>(std::floor(metres * GROUND_UNITS_PER_METRE / static_cast<float>(map.cell_size) + static_cast<float>(map.width) / 2));
        };
        for (const SceneryItem& item : map.cell(column(touched.place.x), column(touched.place.y)).scenery) {
            look_at(item.kind, item.position, item.radius, false);
        }
    };
    std::erase_if(m_original, [&](Touched& touched) {
        identify(touched);
        if (touched.found) {
            touched.kind = touched.found->kind;
            touched.place = touched.found->place;
            touched.radius = touched.found->radius;
            touched.is_placed = touched.found->is_placed;
        }
        return !touched.found;
    });
    std::vector<const RideEvent*> events;
    for (const RideEvent& event : ours) {
        if (event.kind == RideEventKind::HIT_OBJECT) {
            events.push_back(&event);
        }
    }
    const bool is_same = std::ranges::equal(m_original, events, [](const Touched& touched, const RideEvent* event) {
        return touched.rider == event->rider && touched.kind == event->object_kind && std::bit_cast<u32>(touched.impulse) == std::bit_cast<u32>(event->strength);
    });
    for (const Touched& touched : m_original) {
        const Rider& rider = *before.riders.find(touched.rider);
        if (rider.control != RiderControl::COMPUTER) {
            continue;
        }
        m_touches++;
        const auto [open, is_new] = m_open.try_emplace({touched.rider.index, {touched.place.x, touched.place.y}}, m_hits.size(), seconds);
        if (!is_new && seconds - open->second.second <= APART) {
            open->second.second = seconds;
            SceneryHit& hit = m_hits[open->second.first];
            hit.impulse = std::max(hit.impulse, touched.impulse);
            continue;
        }
        open->second = {m_hits.size(), seconds};
        const auto wish = m_wishes_before.find(touched.rider.index);
        const float margin = before.content.riders.drive_styles.find(rider.character.drive)->edge_margin;
        const auto touch = m_touched_by_others.find(touched.rider.index);
        m_hits.push_back({
            .seconds = seconds,
            .rider = touched.rider,
            .kind = touched.kind,
            .place = touched.place,
            .impulse = touched.impulse,
            .lap = rider.info.lap,
            .reason = reasonFor(before, rider, touched),
            .is_after_target = wish != m_wishes_before.end() && wish->second.wanted != RR_clampF(wish->second.cruise_offset, wish->second.left_edge + margin, wish->second.right_edge - margin),
            .is_at_start = wish == m_wishes_before.end(),
            .was_off_road = isOffRoad(before, rider),
            .was_touched = touch != m_touched_by_others.end() && seconds - touch->second < 2,
            .was_upright = rider.machine.state <= BikeState::RIDING,
            .has_rider = rider.machine.rider_on,
        });
    }
    for (const RideEvent& event : ours) {
        const bool is_touch = event.kind == RideEventKind::BIKES_TOUCH || event.kind == RideEventKind::HIT_RIDER || event.kind == RideEventKind::BLOW ||
                              event.kind == RideEventKind::BIKE_KICKED || event.kind == RideEventKind::WHEEL_JAMMED;
        if (is_touch) {
            m_touched_by_others[event.rider.index] = seconds;
            if (event.other) {
                m_touched_by_others[event.other.index] = seconds;
            }
        }
    }
    m_original.clear();
    m_wishes_before = std::exchange(m_wishes, {});
    return is_same;
}

HitSummary summarize(const std::vector<SceneryHit>& hits) {
    HitSummary sum;
    for (std::size_t i = 0; i < hits.size(); i++) {
        const SceneryHit& hit = hits[i];
        if (!hit.has_rider) {
            sum.without_rider++;
            continue;
        }
        const auto reason = static_cast<std::size_t>(hit.reason);
        sum.all++;
        sum.by_reason[reason]++;
        sum.by_kind[hit.kind][reason]++;
        sum.hard += hit.impulse > HARD_HIT ? 1 : 0;
        sum.off_road[reason] += hit.was_off_road ? 1 : 0;
        sum.after_target[reason] += hit.is_after_target ? 1 : 0;
        sum.at_start += hit.is_at_start ? 1 : 0;
        sum.touched[reason] += hit.was_touched ? 1 : 0;
        sum.tumbling[reason] += hit.was_upright ? 0 : 1;
        sum.later_rounds += hit.lap > 0 ? 1 : 0;
        // Together: each thing once for all who hit it within 3 seconds of the first.
        constexpr float TOGETHER = 3;
        std::set<u32> riders = {hit.rider.index};
        bool is_first = true;
        int things = 1;
        for (std::size_t j = 0; j < hits.size(); j++) {
            const SceneryHit& other = hits[j];
            if (j == i || !other.has_rider) {
                continue;
            }
            const bool is_same_thing = other.place.x == hit.place.x && other.place.y == hit.place.y;
            if (is_same_thing && j < i && hit.seconds - other.seconds <= TOGETHER) {
                is_first = false;
            }
            if (is_same_thing && j > i && other.seconds - hit.seconds <= TOGETHER) {
                riders.insert(other.rider.index);
            }
            if (!is_same_thing && j > i && other.rider == hit.rider && other.seconds - hit.seconds <= TOGETHER) {
                things++;
            }
        }
        if (is_first && riders.size() >= 2) {
            sum.together++;
            sum.together_by_reason[reason]++;
            sum.together_after_target += hit.is_after_target ? 1 : 0;
            sum.most_together = std::max(sum.most_together, static_cast<int>(riders.size()));
        }
        sum.several_things += things >= 2 ? 1 : 0;
    }
    return sum;
}
