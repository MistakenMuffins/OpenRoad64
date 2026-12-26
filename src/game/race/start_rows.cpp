// Where the rows of the grid behind the original's stand: on the road that leads to the start, however it bends.
// The original has 14 riders at most, whose rows go straight back from the start. With many more those would end
// beside the road, or on top of the hill that the road goes through.
#include <optional>

#include "game/core/angles.hpp"
#include "game/race/roads.hpp"

namespace {

// Goes along the roads, away from the start.
class RoadBack {
public:
    explicit RoadBack(const RoadWalk& walk) : m_walk(walk) {
        int dir = 1;
        const int node = RR_roadNodeNearest(walk.roads, walk.track.start, dir);
        const float t = RR_roadNodeT(walk, walk.track.start, node, dir);
        // The same curve from its other end.
        m_node = node + dir * 2;
        m_dir = -dir;
        m_from = RR_bezier2Point(curve(), 1 - t);
        m_part = static_cast<int>((1 - t) * PARTS);
    }

    // The place so much further back, turned the way that the riders look. Nothing where the roads end.
    std::optional<TrackPlace> goOn(float dist) {
        while (true) {
            if (m_part >= PARTS) {
                if (!nextCurve()) {
                    return std::nullopt;
                }
                m_part = 0;
            }
            const Vec2f to = RR_bezier2Point(curve(), static_cast<float>(m_part + 1) / PARTS);
            const Vec2f way = RR_vec2Sub(to, m_from);
            const float length = RR_vec2Length(way);
            if (length > dist) {
                const float share = dist / length;
                m_from = {m_from.x + way.x * share, m_from.y + way.y * share};
                return TrackPlace{m_from.x, m_from.y, RR_angleWrap(RR_atan2Fast(-way.y, -way.x))};
            }
            dist -= length;
            m_from = to;
            m_part++;
        }
    }

private:
    static constexpr int PARTS = 32;  // straight pieces of a curve

    Bezier2 curve() const { return m_walk.curve(m_node, m_dir); }

    // A world that a mod made may have roads that just stop.
    bool isThere(int node) const { return node >= 0 && node < static_cast<int>(m_walk.roads.nodes.size()); }

    bool nextCurve() {
        const Vec2f way = RR_bezier2Tangent(curve(), 1);
        const int next = m_node + m_dir * 2;
        if (!isThere(next)) {
            return false;
        }
        const RoadNodeType last_type = m_dir > 0 ? RoadNodeType::ROAD_END : RoadNodeType::ROAD_START;
        if (m_walk.node(next).type != last_type) {
            m_node = next;
            return isThere(next + m_dir * 2);
        }
        if (!isThere(next + m_dir)) {
            return false;
        }
        // Over a junction: the road that goes on the straightest.
        float straightest = 0;  // none that turns off by more than a right angle
        bool is_found = false;
        for (const int end : m_walk.node(next + m_dir).next_roads) {
            const int node = m_walk.end(end);
            const int dir = m_walk.node(node).type == RoadNodeType::ROAD_START ? 1 : -1;
            const float straightness = RR_vec2Dot(way, RR_bezier2Tangent(m_walk.curve(node, dir), 0));
            if (node != next && straightness > straightest) {
                straightest = straightness;
                m_node = node;
                m_dir = dir;
                is_found = true;
            }
        }
        return is_found;
    }

    const RoadWalk& m_walk;
    int m_node = 0;
    int m_dir = 1;
    int m_part = 0;  // on the way to this piece's end
    Vec2f m_from;
};

}  // namespace

void buildStartRows(TrackPath& path, const RoadWalk& walk) {
    constexpr int MOST_ROWS = 200;
    constexpr float FREE_ROUND = 50;  // of a circuit, so that the last ones don't stand before the first
    const bool is_circuit = path.start != 0;
    const float most_dist = path.lap_length - FREE_ROUND;
    RoadBack road(walk);
    std::optional<TrackPlace> place = road.goOn(TrackPath::ORIGINAL_ROWS * TrackPath::ROW_LENGTH);
    for (int row = TrackPath::ORIGINAL_ROWS; place && row < MOST_ROWS; row++) {
        if (is_circuit && static_cast<float>(row) * TrackPath::ROW_LENGTH > most_dist) {
            break;
        }
        path.start_rows.push_back(*place);
        place = road.goOn(TrackPath::ROW_LENGTH);
    }
}
