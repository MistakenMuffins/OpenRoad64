// Where something is beside a track's road: for riders who go for it, and for scripts.
#pragma once

#include <limits>
#include <optional>

#include "game/race/track_path.hpp"

struct RoadPlace {
    int node = 0;      // the curve that it is beside, as RacerInfo::node
    float t = 0;       // and where on it
    float dist = 0;    // metres along the road, from where the search began
    float offset = 0;  // to the right of the middle of the road
};

// The place on the road that is nearest to `pos`, of the next `farthest` metres from node `from` on; at least that node's curve is
// searched. Nothing if the track has no path.
std::optional<RoadPlace> findRoadPlace(const TrackPath& path, const Vec2f& pos, int from = 0, float farthest = std::numeric_limits<float>::max());

// How far to the right of the riders' line that is which lies `offset` to the right of the road's middle there.
std::optional<float> offsetFromLine(const TrackPath& path, const RoadPlace& place, float offset);
