// All the roads of the world, for whoever finds their own way on them and isn't bound to a race's path: the free cars. It is made once
// with the race's content, from the original's network and the roads that mods have drawn, and never changes, so all copies of a race
// share it.
//
// A road runs from its first end to its last. Ends have numbers: 2 * road is the first one of a road, 2 * road + 1 the last. Whoever
// says "end 5" as a way to go means: into road 2 from its last end, so against it. The original's junctions are triangles of short
// roads, so each way through a junction is a road of its own.
#pragma once

#include <array>
#include <span>
#include <vector>

#include "assets/world_map.hpp"
#include "game/race/bezier2.hpp"

constexpr int NO_CURVE = -1;
constexpr int NO_END = -1;

// Somewhere on the middle of a road: t from 0 to 1 on one of its curves.
struct MapPlace {
    int curve = NO_CURVE;
    float t = 0;
};

// How wide it is there in metres, as somebody sees it who drives from the road's first end to its last.
struct RoadSides {
    float left = 0, right = 0;            // from the middle to the edges
    float left_side = 0, right_side = 0;  // the shoulders
    float lane = 0;  // from the middle of the road to the middle of the lane that the original's traffic takes, on either side
};

struct RoadCurve {
    Bezier2 shape;
    float length = 0;
    float from_start = 0;  // metres along the road to where it begins
    int road = 0;
    RoadSides at_a, at_b;
};

// Something on a road or its shoulders that never moves (road_blocks.hpp). As somebody sees it who drives from the road's first end to
// its last.
struct RoadBlock {
    float from = 0, to = 0;     // t on its curve
    float left = 0, right = 0;  // metres to the right of the road's middle
    float bottom = 0, top = 0;  // metres, in the world: it may also be on a bridge above the road, or below it
    bool is_on_road = false;    // else only on a shoulder, or at the very edge
};

// Another road that begins where one ends.
struct RoadExit {
    int end = NO_END;
    bool is_sharp = false;  // it goes back the way one came: nobody can take it without turning round
};

// How to get somewhere.
struct RoadTrip {
    bool is_found = false;
    float dist = 0;            // metres, with some more for turning round
    bool turns_round = false;  // first of all, on the road where it begins
    std::array<int, 3> ends = {NO_END, NO_END, NO_END};  // the next roads to take, as far as it goes without turning round
};

class RoadMap {
public:
    // Without the world it doesn't know what stands on the roads.
    explicit RoadMap(std::span<const RoadNetwork* const> networks, const WorldMap* world = nullptr);

    bool empty() const { return m_curves.empty(); }
    int curveCount() const { return static_cast<int>(m_curves.size()); }
    int endCount() const { return static_cast<int>(m_exits.size()); }
    const RoadCurve& curve(int number) const { return m_curves[static_cast<std::size_t>(number)]; }
    std::span<const RoadExit> exits(int end) const { return m_exits[static_cast<std::size_t>(end)]; }
    float roadLength(int road) const { return m_roads[static_cast<std::size_t>(road)].length; }

    // Those on the road itself come first.
    std::span<const RoadBlock> blocks(int curve) const { return m_blocks[static_cast<std::size_t>(curve)]; }

    // The curve that comes after this one on the same road, or NO_CURVE at its end.
    int nextCurve(int curve, bool is_against) const;
    // The end that one comes to on this road.
    static int endAhead(int road, bool is_against) { return road * 2 + (is_against ? 0 : 1); }
    // The first place of a road that one enters there, and which way one drives on it then.
    MapPlace placeAt(int end) const;
    static bool isAgainst(int end) { return end % 2 != 0; }

    Vec2f middleAt(const MapPlace& place) const { return RR_bezier2Point(curve(place.curve).shape, place.t); }
    Vec2f alongAt(const MapPlace& place, bool is_against) const;
    // Left and right as those see it who drive that way.
    RoadSides sidesAt(const MapPlace& place, bool is_against) const;
    // Metres from the road's first end.
    float distOf(const MapPlace& place) const { return curve(place.curve).from_start + place.t * curve(place.curve).length; }

    // The nearest place on one curve, and how far away that is.
    MapPlace nearestOn(int curve, const Vec2f& pos, float& dist) const;
    // The nearest one on all roads. With a direction (1 long) roads that run across it count as a few metres further away. No place
    // without any roads.
    MapPlace nearest(const Vec2f& pos, const Vec2f& along = {}) const;
    // The same for something that was at `last` a moment ago: on that curve or one next to it.
    MapPlace follow(const MapPlace& last, const Vec2f& pos) const;

    // The shortest way from one place to another for somebody who drives that way now.
    RoadTrip findTrip(const MapPlace& from, bool is_against, const MapPlace& to) const;

private:
    struct Road {
        int first_curve = 0;
        int curve_count = 0;
        float length = 0;
    };
    // The curves whose surroundings reach into a square of the map.
    struct Square {
        std::vector<int> curves;
    };

    void add(const RoadNetwork& network);
    void findSharpExits();
    void buildSquares();
    int squareAt(int x, int y) const { return y * m_columns + x; }

    std::vector<Road> m_roads;
    std::vector<RoadCurve> m_curves;
    std::vector<std::vector<RoadBlock>> m_blocks;  // by curve
    std::vector<std::vector<RoadExit>> m_exits;  // by the end that one comes to
    std::vector<Square> m_squares;
    Vec2f m_corner;
    float m_square_size = 1;
    int m_columns = 0, m_rows = 0;
};
