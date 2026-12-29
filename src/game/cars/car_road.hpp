// The way ahead of a free car: the roads that it has chosen, or a straight line across country. All as it sees it itself: left and
// right are the driver's.
#pragma once

#include <array>
#include <span>

#include "game/cars/car_self.hpp"
#include "game/riders/way.hpp"

struct CarSpot : RoadSpot {
    float lane = 0;  // from the middle of the road to the middle of its lane, to the right
};

// A part of the way ahead that is on one curve.
struct CarPiece {
    int curve = NO_CURVE;
    bool is_against = false;
    float t = 0;     // where on the curve it begins
    float dist = 0;  // metres to there
};

class CarRoad {
public:
    static constexpr float SPACE = 6;  // metres between two spots, or a little less
    static constexpr std::size_t MOST_SPOTS = 64;

    // Along its road from where it is, and on along the next ones that it has chosen.
    CarRoad(const CarSelf& self, float metres);
    // Straight to that place.
    CarRoad(const Vec2f& from, const Vec2f& to, float metres);

    std::span<const CarSpot> spots() const { return {m_spots.data(), m_count}; }
    // The curves that it goes along; none across country.
    std::span<const CarPiece> pieces() const { return {m_pieces.data(), m_piece_count}; }
    const CarSpot& here() const { return m_spots[0]; }
    float length() const { return m_spots[m_count - 1].dist; }
    // The road stops there, and no other one goes on.
    bool hasEnd() const { return m_has_end; }
    // At that distance; no further than the last spot.
    CarSpot spotAt(float dist) const;
    // The one beside which `pos` is.
    const CarSpot& nearestTo(const Vec2f& pos) const;

private:
    std::array<CarSpot, MOST_SPOTS> m_spots;
    std::size_t m_count = 0;
    std::array<CarPiece, 48> m_pieces;
    std::size_t m_piece_count = 0;
    float m_widest_gap = 0;  // between two spots in a row
    bool m_has_end = false;
};

// The line that it follows: its lane, or so many metres to the right of the road's middle.
struct CarLine {
    bool is_in_lane = true;
    float offset = 0;

    float at(const CarSpot& spot) const { return is_in_lane ? spot.lane : offset; }
};
