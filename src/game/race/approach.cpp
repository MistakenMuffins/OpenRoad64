#include "approach.hpp"

#include <algorithm>
#include <cmath>

#include "game/core/angles.hpp"
#include "game/core/numbers.hpp"
#include "game/race/racer_info.hpp"
#include "game/race/track_path.hpp"

namespace {

constexpr float BEGINS = TrackPath::ORIGINAL_ROWS * TrackPath::ROW_LENGTH;  // metres before the start

bool isNeeded(const Ride& ride) {
    constexpr std::size_t ORIGINAL_PLACES = TrackPath::ORIGINAL_ROWS * 3;
    return ride.world.race.order.size() > ORIGINAL_PLACES && !ride.path.start_rows.empty();
}

int rowCount(const TrackPath& path) { return static_cast<int>(path.start_rows.size()); }

// The middle of a row; before the first and behind the last one it goes straight on.
Vec2f rowMiddle(const TrackPath& path, int row) {
    const int there = std::clamp(row, 0, rowCount(path) - 1);
    const TrackPlace& place = path.start_rows[static_cast<std::size_t>(there)];
    const float ahead = static_cast<float>(there - row) * TrackPath::ROW_LENGTH;
    return {place.x + ahead * consoleCos(place.heading), place.y + ahead * consoleSin(place.heading)};
}

// From half way to the row behind to half way to the one before: so the pieces join smoothly.
Bezier2 rowCurve(const TrackPath& path, int row) {
    const Vec2f middle = rowMiddle(path, row);
    const auto half_way = [&](const Vec2f& other) { return Vec2f{(middle.x + other.x) * 0.5f, (middle.y + other.y) * 0.5f}; };
    return {half_way(rowMiddle(path, row + 1)), half_way(rowMiddle(path, row - 1)), middle};
}

float behindAt(int row, float t) { return BEGINS + (static_cast<float>(row) + 0.5f - t) * TrackPath::ROW_LENGTH; }

}  // namespace

std::optional<ApproachPlace> approachAt(const Ride& ride, const Rider& rider, const Vec2f& pos) {
    constexpr float MOST_DIST = 100;  // as RR_pathCross
    if (rider.info.has_reached_path || !isNeeded(ride)) {
        return std::nullopt;
    }
    const std::vector<TrackPlace>& rows = ride.path.start_rows;
    const auto nearest = std::ranges::min_element(rows, {}, [&](const TrackPlace& row) { return RR_vec2DistanceSq({row.x, row.y}, pos); });
    const int row = static_cast<int>(nearest - rows.begin());
    ApproachPlace place = {.curve = rowCurve(ride.path, row), .t = 0.5f};
    // Twice, as the way bends.
    for (int i = 0; i < 2; i++) {
        const Vec2f way = RR_vec2Sub(pos, RR_bezier2Point(place.curve, place.t));
        place.t += RR_vec2Dot(way, RR_bezier2Tangent(place.curve, place.t)) / TrackPath::ROW_LENGTH;
        // Behind the last row it goes straight on.
        place.t = RR_clampF(place.t, row == rowCount(ride.path) - 1 ? -MOST_DIST : 0, 1);
    }
    place.behind = behindAt(row, place.t);
    const Vec2f way = RR_vec2Sub(pos, RR_bezier2Point(place.curve, place.t));
    place.offset = -RR_vec2Dot(way, RR_bezier2Normal(place.curve, place.t));
    if ((row == 0 && place.t >= 1) || std::fabs(place.offset) > MOST_DIST) {
        return std::nullopt;
    }
    return place;
}

std::optional<ApproachPlace> approachBefore(const Ride& ride, float behind) {
    if (!isNeeded(ride) || behind <= BEGINS) {
        return std::nullopt;
    }
    const float rows = (behind - BEGINS) / TrackPath::ROW_LENGTH + 0.5f;  // see behindAt
    const int row = std::min(wholePart(rows), rowCount(ride.path) - 1);
    const float t = 1 - (rows - static_cast<float>(row));
    return ApproachPlace{.curve = rowCurve(ride.path, row), .t = t, .offset = 0, .behind = behind};
}

bool isOnApproach(const Ride& ride, const Rider& rider) { return !rider.info.has_reached_path && approachBefore(ride, -trackPosOf(ride.world, rider).dist); }

bool crossPath(const Ride& ride, const Rider& rider, const Vec2f& pos, int& seg, float& dist, float& t, Vec2f& dir) {
    if (seg == 0) {
        if (const std::optional<ApproachPlace> place = approachAt(ride, rider, pos)) {
            dist = place->offset;
            t = 0;
            dir = RR_bezier2Normal(place->curve, place->t);
            return true;
        }
    }
    Vec2f out;
    return RR_pathCross(ride.path, pos, seg, dist, t, out, dir);
}
