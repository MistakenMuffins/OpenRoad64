// The way to the start for those who stand behind the original's grid: along its further rows, see start_rows.cpp. The track's path
// begins at the start. The original only finds riders up to two curves behind that, so with many riders the last ones wouldn't
// know where to go. In races with no more riders than the original's grid has places, nothing here is used.
#pragma once

#include <optional>

#include "game/physics/ride.hpp"
#include "game/race/bezier2.hpp"

struct ApproachPlace {
    Bezier2 curve;  // the piece of the way, towards the start
    float t = 0;    // where on it
    float offset = 0;  // to the right of its middle
    float behind = 0;  // metres to the start
};

// Where `pos` is on the way to the start. Nothing if it isn't there, but on the path, or if he has already been on the path: in a
// circuit he comes past here again in each lap.
std::optional<ApproachPlace> approachAt(const Ride& ride, const Rider& rider, const Vec2f& pos);
// The middle of that way, so many metres before the start. Nothing if that is on the path.
std::optional<ApproachPlace> approachBefore(const Ride& ride, float behind);
// Whether he hasn't come to the path yet, by how far he got in the race.
bool isOnApproach(const Ride& ride, const Rider& rider);

// RR_pathCross for a rider: on the way to the start he is at the beginning of the path, beside it as far as he is beside that way.
bool crossPath(const Ride& ride, const Rider& rider, const Vec2f& pos, int& seg, float& dist, float& t, Vec2f& dir);
