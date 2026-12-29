#include "game/cars/beside_road.hpp"

#include <algorithm>
#include <cmath>

#include "game/race/racer_info.hpp"
#include "game/riders/way.hpp"

namespace {

// Which place of the path it is beside. Whoever isn't on the road may have come to another part of it: all of it is looked through now
// and then, each car in a step of its own.
WayPlace placeBeside(const Ride& ride, const Vehicle& car, const Vec2f& pos) {
    constexpr std::uint32_t SEARCH_STEPS = 28;  // as for riders who have lost the road
    const bool searches = !car.state.beside.is_on_road && (ride.world.step + static_cast<std::uint32_t>(car.number)) % SEARCH_STEPS == 0;
    return searches ? nearestPlace(ride.path, pos) : followPlace(ride.path, {car.node, RR_clampF(car.t, 0, 1)}, pos);
}

}  // namespace

Extents extentsOf(const Vehicle& car, const Vec3f& front, const Vec2f& along) {
    Vec2f way = RR_vec3ToVec2(front);
    RR_vec2Normalize(way);
    const float straight = std::fabs(RR_vec2Dot(way, along));
    const float turned = std::fabs(way.x * along.y - way.y * along.x);
    return {.along = 0.5f * (straight * car.length + turned * car.width), .across = 0.5f * (straight * car.width + turned * car.length)};
}

void updateBeside(const Ride& ride, Vehicle& car) {
    constexpr float BESIDE_END = 1;  // metres from an end of the path, where it has no place of its own any more
    const TrackPath& path = ride.path;
    CarBeside& beside = car.state.beside;
    if (path.nodes.empty()) {
        beside = {};
        return;
    }
    const Vec2f pos = RR_vec3ToVec2(car.body.pos_next);
    const WayPlace place = placeBeside(ride, car, pos);
    RacerInfo info;
    RR_racerInfoReset(path, info);
    RR_racerInfoAdvance(path, info, place.node, place.t);
    car.node = info.node;
    car.t = info.t;
    car.node_length = info.node_length;
    car.node_dist = info.node_dist;
    car.dist = info.node_dist + info.t * info.node_length;

    const RoadSpot spot = RoadAhead(path, place, false, 0).here();
    const Vec2f speed = RR_vec3ToVec2(car.body.vel);
    const Extents extents = extentsOf(car, car.body.axes_next.x, spot.along);
    car.offset = spot.offsetOf(pos);
    car.dir = RR_vec2Dot(spot.along, RR_vec3ToVec2(car.body.axes_next.x)) < 0 ? -1.0f : 1.0f;
    beside.along_speed = RR_vec2Dot(speed, spot.along);
    beside.side_speed = RR_vec2Dot(speed, spot.toRight());
    beside.half_length = extents.along;
    beside.half_width = extents.across;
    const bool is_beside = std::fabs(spot.alongOf(pos)) < BESIDE_END + extents.along;
    beside.is_at_road = is_beside && car.offset + extents.across > -spot.left - spot.left_side && car.offset - extents.across < spot.right + spot.right_side;
    beside.height = beside.is_at_road ? car.body.pos_next.z - roadHeight(path, ride.ground, place.node, place.t) : 0;
    beside.is_on_road = beside.is_at_road && std::fabs(beside.height) < OTHER_LEVEL;
}

void lieAsTraffic(Vehicle& car) {
    car.state.beside = {.is_at_road = true, .is_on_road = true, .along_speed = car.dir * car.body.speed, .half_length = car.length * 0.5f, .half_width = car.width * 0.5f};
}

const TrackPath* racePathOf(const World& world) {
    const TrackKind* const track = world.content.tracks.find(world.track);
    return track != nullptr && track->path && !track->path->nodes.empty() ? track->path.get() : nullptr;
}

float gapAlong(const TrackPath& path, float from, float to) {
    const float gap = to - from;
    return path.start != 0 && path.lap_length > 0 ? std::remainder(gap, path.lap_length) : gap;
}

bool isFreeCarOn(const World& world, const TrackPath& path, const RoadPiece& piece, float seconds) {
    const auto touches = [](float gap, float speed, float reach) { return RR_minF(gap, gap + speed) < reach && RR_maxF(gap, gap + speed) > -reach; };
    return std::ranges::any_of(world.race.traffic, [&](VehicleId id) {
        const Vehicle* const car = world.vehicles.find(id);
        if (car == nullptr || !car->is_free || !car->state.beside.is_on_road) {
            return false;
        }
        const CarBeside& beside = car->state.beside;
        return touches(gapAlong(path, piece.dist, car->dist), beside.along_speed * seconds, piece.half_length + beside.half_length) &&
               touches(car->offset - piece.offset, beside.side_speed * seconds, piece.half_width + beside.half_width);
    });
}
