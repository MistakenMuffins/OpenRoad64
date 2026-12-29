// Where a drawn road leaves another one: a piece without lines that gets wider towards the old road, as at the game's own
// junctions. Its first row lies exactly on the old road's edge, the last one is where the road itself begins.
#pragma once

#include <functional>
#include <vector>

#include "road_edges.hpp"
#include "road_maker.hpp"

// Seen from above. "Left" and "right" are those of somebody who leaves the old road.
class MouthPlan {
public:
    static constexpr int ROWS = 6;  // and one more, the last

    // Nothing if the edge has no room for it. It moves along the edge as far as it has to.
    static std::optional<MouthPlan> make(RoadEdge edge, float half_width);

    const RoadEdge& edge() const { return m_edge; }
    const Vec2f& place() const { return m_place; }  // in the middle of its beginning
    const Vec2f& out() const { return m_out; }      // the road's way there, 1 long
    float reach() const { return m_reach; }         // so far its beginning goes to both sides
    float depth() const { return m_depth; }         // so far out the road itself begins
    Vec2f end() const { return {m_place.x + m_out.x * m_depth, m_place.y + m_out.y * m_depth}; }

    // `part`: from 0 at the old road to 1 where the road begins.
    Vec2f corner(float part, bool is_left) const;
    Vec2f outward(float part, bool is_left) const;  // away from the road, 1 long
    // From left to right: parts of the way across, at which each row has a corner.
    const std::vector<float>& columns() const { return m_columns; }
    // A place in a row. The height is only by how much the old edge is above the straight line between its ends there.
    Vec3f pointIn(float part, float across) const;
    // On the old edge, and which way it leaves the old road there.
    Vec3f onEdge(float across) const { return m_edge.pointAt(m_from + across * 2 * m_reach); }
    Vec2f edgeOutward(float across) const;

private:
    RoadEdge m_edge;
    Vec2f m_place, m_out;
    float m_half_width = 0;
    float m_reach = 0;  // half the length of its beginning
    float m_from = 0;   // on the edge's line
    float m_depth = 0;
    std::vector<float> m_columns;
};

// Nothing too if the ground is too steep to leave the road there.
std::optional<MouthPlan> possibleMouth(const WorldMap& map, const RoadEdge& edge, float half_width);

using HeightAt = std::function<std::optional<float>(const Vec2f& place, float near)>;
// `heights`: of the left and the right corner of each row.
RoadMouth mouthOf(const MouthPlan& plan, const std::vector<std::array<float, 2>>& heights, const HeightAt& ground, bool has_edge_lines);
