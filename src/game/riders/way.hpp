// The track's path for those who ride along it in either direction. The original's riders only know the way forward
// (racer_info.hpp): their place is only looked for ahead of them, and whoever looks the other way counts as lost.
#pragma once

#include <array>
#include <cstddef>
#include <span>

#include "game/core/numbers.hpp"
#include "game/physics/ride.hpp"

// On the curve from that node on; t from 0 to 1.
struct WayPlace {
    int node = 0;
    float t = 0;
};

// So many metres further along the path, below 0: back. It stops at the ends of a path that isn't a circuit.
WayPlace placeFrom(const TrackPath& path, WayPlace from, float dist);
// The metres from one to the other, below 0: b is behind a. On a circuit the shorter way round.
float wayBetween(const TrackPath& path, const WayPlace& a, const WayPlace& b);
// The nearest place on the path.
WayPlace nearestPlace(const TrackPath& path, const Vec2f& pos);
// The same for something that was at `last` a step ago, which takes less time.
WayPlace followPlace(const TrackPath& path, const WayPlace& last, const Vec2f& pos);

Vec2f middleAt(const TrackPath& path, const WayPlace& place);
// How far `pos` is to the right of the road's middle there, as the race goes.
float offsetAt(const TrackPath& path, const WayPlace& place, const Vec2f& pos);

inline WayPlace placeOf(const Rider& rider) { return {rider.info.node, RR_clampF(rider.info.t, 0, 1)}; }

// What RR_racerTrackUpdate and crossPath do for the others: where they are beside the path, and how far they got in the race,
// which can also become less. They are always found, however far from the road they are.
void updatePlace(Ride& ride, Rider& rider);

// --- The road ahead ---

// All as those see it who ride that way: left and right are theirs.
struct RoadSpot {
    float dist = 0;  // metres from them
    Vec2f middle;
    Vec2f along;     // the way on, 1 long
    float left = 0, right = 0;            // from the middle to the edges
    float left_side = 0, right_side = 0;  // how wide the shoulders there are
    bool is_junction = false;

    Vec2f toRight() const { return {along.y, -along.x}; }
    Vec2f at(float offset) const { return {middle.x + along.y * offset, middle.y - along.x * offset}; }
    float offsetOf(const Vec2f& pos) const { return (pos.x - middle.x) * along.y - (pos.y - middle.y) * along.x; }
    float alongOf(const Vec2f& pos) const { return (pos.x - middle.x) * along.x + (pos.y - middle.y) * along.y; }
};

class RoadAhead {
public:
    static constexpr float SPACE = 6;  // metres between two spots

    RoadAhead(const TrackPath& path, const WayPlace& from, bool is_backward, float metres);

    std::span<const RoadSpot> spots() const { return {m_spots.data(), m_count}; }
    const RoadSpot& here() const { return m_spots[0]; }
    // At that distance; no further than the last spot.
    RoadSpot spotAt(float dist) const;
    // The one beside which `pos` is.
    const RoadSpot& nearestTo(const Vec2f& pos) const;
    bool isBackward() const { return m_is_backward; }

private:
    std::array<RoadSpot, 48> m_spots;
    std::size_t m_count = 0;
    float m_widest_gap = 0;  // between two spots in a row, in a straight line
    bool m_is_backward;
};
