#include "race_lines.hpp"

#include <cmath>

#include "game/core/float_mode.hpp"
#include "game/race/racer_info.hpp"
#include "game/traffic/spawn.hpp"

RaceLines raceLines(const Assets& assets, const Track& track) {
    constexpr int POLICE_EACH = 6;  // of the places
    const ConsoleFloats float_mode;
    const Ground ground = {assets.world, assets.ride_tuning.surfaces};
    RaceLines lines;
    lines.path = buildTrackPath(track, ground);
    if (!lines.path) {
        return lines;
    }
    const TrackPath& path = *lines.path;
    // `to_left`: in metres from the middle of the road.
    const auto placeAt = [&](int node, float t, float height, float to_left) {
        const Bezier2 curve = path.nodeCurve(node);
        const Vec2f middle = RR_bezier2Point(curve, t), left = RR_bezier2Normal(curve, t);
        return Vec3f{middle.x + left.x * to_left, middle.y + left.y * to_left, height};
    };
    const auto widthsAt = [&](int node) {
        const PathNode& road = path.nodes[static_cast<std::size_t>(node + 1)];
        return std::pair{roadWidth(road.left_width), roadWidth(road.right_width)};
    };
    const auto gateAt = [&](int node, float t) {
        const float height = roadHeight(path, ground, node, t);
        const auto [left, right] = widthsAt(node);
        return RaceLines::Gate{placeAt(node, t, height, left), placeAt(node, t, height, -right)};
    };
    const int count = static_cast<int>(std::ceil(path.path_length / RaceLines::EACH));
    for (int i = 0; i <= count; i++) {
        const float dist = std::fmin(static_cast<float>(i) * RaceLines::EACH, path.path_length);
        int node = 0;
        float t = 0;
        RacerInfo first;
        RR_racerInfoReset(path, first);
        RR_racerInfoPlaceAt(path, dist, first, node, t);
        const float height = roadHeight(path, ground, node, t);
        const bool may_be_here = RR_roadSpotFind(path, dist).has_value();
        const auto [left, right] = widthsAt(node);
        const auto add = [&](RaceLines::Way& way, float to_left, bool goes_on) {
            way.places.push_back(placeAt(node, t, height, to_left));
            way.goes_on.push_back(goes_on);
        };
        add(lines.middle, 0, true);
        add(lines.with_race, -LANE_OFFSET, may_be_here);
        add(lines.against_race, LANE_OFFSET, may_be_here);
        add(lines.people_left, left + 0.5f, true);
        add(lines.people_right, -right - 0.5f, true);
        if (may_be_here && i % POLICE_EACH == 0) {
            lines.police.push_back(placeAt(node, t, height, -right - 0.5f));
        }
        if (i == 0) {
            lines.start = gateAt(node, t);
        }
    }
    lines.finish = gateAt(path.end, path.finish_t);
    return lines;
}
