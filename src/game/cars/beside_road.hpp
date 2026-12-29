// Where a free car is beside the race's road, for those who drive and ride along that and meet it there: Vehicle::dist, offset and dir,
// and CarBeside. A vehicle of the traffic is always in its lane and looks along it; a free one can lie across the road, come sideways, or
// be on another road under a bridge.
#pragma once

#include "game/physics/ride.hpp"

struct TrackPath;

// The race's road; nullptr if there is none.
const TrackPath* racePathOf(const World& world);

// So many metres above or below something a car is on another road, or on its way down from there.
constexpr float OTHER_LEVEL = 3.5f;

// Every step, once it has moved.
void updateBeside(const Ride& ride, Vehicle& car);
// The same for one of the traffic that was just taken over.
void lieAsTraffic(Vehicle& car);

// How much room something takes up that looks along `front`, seen along the road: half of it each.
struct Extents {
    float along = 0;
    float across = 0;
};
Extents extentsOf(const Vehicle& car, const Vec3f& front, const Vec2f& along);

// From one place along the track to another, below 0 behind; on a circuit the shorter way round, in whichever lap they are.
float gapAlong(const TrackPath& path, float from, float to);

// A piece of the race's road: `offset` is its middle, to the right of the road's.
struct RoadPiece {
    float dist = 0;
    float half_length = 0;
    float offset = 0;
    float half_width = 1000;  // all of the road
};
// Whether a free car is there, or will be in the next `seconds`.
bool isFreeCarOn(const World& world, const TrackPath& path, const RoadPiece& piece, float seconds = 0);
