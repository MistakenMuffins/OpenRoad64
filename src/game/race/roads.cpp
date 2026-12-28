#include "roads.hpp"

#include "game/core/angles.hpp"

int RR_roadOfNode(const RoadNetwork& roads, int node) {
    // The junctions at both ends count as part of the road.
    for (std::size_t i = 0; i + 1 < roads.ends.size(); i += 2) {
        if (node >= roads.ends[i] - 1 && node <= roads.ends[i + 1] + 1) {
            return static_cast<int>(i);
        }
    }
    return NO_ROAD;
}

int RR_roadNodeNearest(const RoadNetwork& roads, const TrackPlace& place, int& dir) {
    const Vec2f heading = {consoleCos(place.heading), consoleSin(place.heading)};
    bool is_found = false;
    int nearest = 1;
    float best_dist = 0;
    for (std::size_t i = 1; i + 2 < roads.nodes.size(); i++) {
        const RoadNode* const node = &roads.nodes[i];
        if (node->type != RoadNodeType::POINT && node->type != RoadNodeType::ROAD_START) {
            continue;
        }
        const Bezier2 curve = {{node[0].x, node[0].y}, {node[2].x, node[2].y}, {node[1].x, node[1].y}};
        const float dist = RR_bezier2DistanceRough(curve, {place.x, place.y});
        if (dist < best_dist || !is_found) {
            best_dist = dist;
            is_found = true;
            const bool is_against = RR_vec2Dot(RR_bezier2Tangent(curve, 0.5f), heading) < 0;
            dir = is_against ? -1 : 1;
            nearest = static_cast<int>(i) + (is_against ? 2 : 0);
        }
    }
    return nearest;
}

// Where the line through the place, square to its heading, crosses the curve.
float curveT(const Bezier2& curve, const TrackPlace& place) {
    const Vec2f pos = {place.x, place.y};
    const Vec2f line_end = RR_vec2Add({consoleSin(place.heading), -consoleCos(place.heading)}, pos);
    float t = 0;
    float dist = 0;
    Vec2f out;
    if (!RR_bezier2CrossLine(curve, t, pos, line_end, out, dist)) {
        return 1;
    }
    if (t > 1) {
        return 1;
    }
    return t < 0 ? 0 : t;
}

float RR_roadNodeT(const RoadWalk& walk, const TrackPlace& place, int node, int dir) {
    return curveT(walk.curve(node, dir), place);
}

int RR_junctionNext(const Track& track, int step, const RoadNode& junction) {
    for (std::size_t i = static_cast<std::size_t>(step); i < track.road_ends.size(); i++) {
        for (const int road : junction.next_roads) {
            if (track.road_ends[i] == road) {
                return road;
            }
        }
    }
    return junction.next_roads.empty() ? NO_ROAD : junction.next_roads.front();
}

NetworkPlace RR_roadNodeNext(const RoadWalk& walk, const NetworkPlace& from) {
    int next_road = from.road;
    int next_node = from.node + from.dir * 2;
    int step = from.step;
    const RoadNodeType last_type = from.dir > 0 ? RoadNodeType::ROAD_END : RoadNodeType::ROAD_START;
    if (walk.node(next_node).type == last_type) {
        next_road = RR_junctionNext(walk.track, step, walk.node(next_node + from.dir));
        if (next_road == NO_ROAD) {
            next_road = from.road;
            next_node = from.node;
        } else {
            step++;
            next_node = walk.end(next_road);
        }
    }
    const RoadNodeType type = walk.node(next_node).type;
    const int dir = type == RoadNodeType::ROAD_START ? 1 : type == RoadNodeType::ROAD_END ? -1 : from.dir;
    return {next_road - (next_road & 1), next_node, dir, step};
}
