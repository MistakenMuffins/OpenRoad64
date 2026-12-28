// The junctions on a track's way and the signs at the start, the finish and the side roads: the middle of the
// decomp's src/ai/route.c.
#include <cmath>
#include <utility>

#include "game/core/angles.hpp"
#include "game/race/roads.hpp"

namespace {

constexpr float ANGLE_STRAIGHT = 0.2617994f;  // 15 degrees
constexpr float ANGLE_TURN = 0.9599311f;      // 55
constexpr float ANGLE_SHARP = 1.9198622f;     // 110

constexpr float SIDE_SIGN_T = 0.667f;    // how far along the side road's first curve
constexpr float SIDE_SIGN_SPACE = 2.35f;  // from its middle
constexpr float SEARCH_FROM = -1000;     // ground units; from below everything
constexpr int MAX_SIDE_ROADS = 2;

// The angle of a direction, a quarter turn to the left of it.
float quarterTurned(const Vec2f& dir) {
    return RR_angleWrap(RR_angleWrap(RR_atan2Fast(dir.y, dir.x)) + PI / 2.0f);
}

void addSign(TrackPath& path, SignKind kind, const Vec2f& place, float heading, const Ground& ground) {
    GroundPoint point;
    point.x = place.x * GROUND_UNITS_PER_METRE;
    point.y = place.y * GROUND_UNITS_PER_METRE;
    point.z = SEARCH_FROM;
    RR_objUpdateGround(ground, point);
    path.signs.push_back({kind, {place.x, place.y, point.z * 0.25f}, RR_eulerToQuat({0, 0, heading})});
}

// One on either side of a road that the track doesn't take.
void RR_sideRoadMarkersAdd(TrackPath& path, const RoadWalk& walk, int node, int dir, float heading, const Ground& ground) {
    const Bezier2 curve = walk.curve(node, dir);
    const Vec2f middle = RR_bezier2Point(curve, SIDE_SIGN_T);
    const Vec2f normal = RR_bezier2Normal(curve, SIDE_SIGN_T);
    const Vec2f aside = {normal.x * SIDE_SIGN_SPACE, normal.y * SIDE_SIGN_SPACE};
    addSign(path, SignKind::SIDE_ROAD, RR_vec2Add(middle, aside), heading, ground);
    addSign(path, SignKind::SIDE_ROAD, RR_vec2Sub(middle, aside), heading, ground);
}

// RR_startMarkersAdd and RR_finishMarkersAdd: one on either edge of the road.
void addGate(TrackPath& path, const RoadWalk& walk, SignKind kind, int node, int dir, float t, const Ground& ground) {
    const Bezier2 curve = walk.curve(node, dir);
    const Vec2f middle = RR_bezier2Point(curve, t);
    const Vec2f normal = RR_bezier2Normal(curve, t);
    const float heading = quarterTurned(normal);
    const RoadNode& nearer = walk.node(t > 0.5f ? node + dir * 2 : node);
    const float left = roadWidth(nearer.left_width) * static_cast<float>(dir);
    const float right = roadWidth(nearer.right_width) * static_cast<float>(dir);
    addSign(path, kind, RR_vec2Add(middle, {left * normal.x, left * normal.y}), heading, ground);
    addSign(path, kind, RR_vec2Sub(middle, {right * normal.x, right * normal.y}), heading, ground);
}

// Notes a junction: which way it goes on from one heading to the other, given those of the roads not taken.
void RR_turnAdd(TrackPath& path, float dist, float from, float to, const std::vector<float>& side_headings) {
    Turn turn;
    turn.dist = dist;
    turn.angle = RR_angleDiff(to, from);
    turn.kind = RR_turnKind(turn.angle);
    if (side_headings.size() == 1) {
        // Away from the other road.
        const float side = RR_angleDiff(side_headings[0], from);
        if (turn.kind == TurnKind::BACK) {
            turn.kind = turn.angle < side ? TurnKind::RIGHT_SHARP : turn.angle > side ? TurnKind::LEFT_SHARP : TurnKind::BACK;
        }
        if (turn.kind == TurnKind::STRAIGHT && turn.angle < 0 && side > 0) {
            turn.kind = TurnKind::RIGHT;
        }
        if (turn.kind == TurnKind::STRAIGHT && turn.angle > 0 && side < 0) {
            turn.kind = TurnKind::LEFT;
        }
    } else if (side_headings.size() == MAX_SIDE_ROADS) {
        float side_min = RR_angleDiff(side_headings[0], from);
        float side_max = RR_angleDiff(side_headings[1], from);
        if (side_min > side_max) {
            std::swap(side_min, side_max);
        }
        if (turn.angle < side_min) {
            turn.kind = turn.kind == TurnKind::BACK ? TurnKind::RIGHT_SHARP : turn.kind;
        } else if (turn.angle > side_max) {
            turn.kind = turn.kind == TurnKind::BACK ? TurnKind::LEFT_SHARP : turn.kind;
        } else {
            turn.kind = TurnKind::STRAIGHT;  // between the two
        }
    }
    path.turns.push_back(turn);
}

// The headings of the other roads at a junction; they get their signs on the way.
std::vector<float> sideRoads(TrackPath& path, const RoadWalk& walk, const RoadNode& junction, int from_node, int to_node, float heading, const Ground& ground) {
    std::vector<float> headings;
    for (const int road : junction.next_roads) {
        const int node = walk.end(road);
        if (node == to_node || node == from_node) {
            continue;
        }
        const int dir = (road & 1) == 0 ? 1 : -1;
        headings.push_back(quarterTurned(RR_bezier2Tangent(walk.curve(node, dir), 1)));
        RR_sideRoadMarkersAdd(path, walk, node, dir, heading, ground);
    }
    return headings;
}

}  // namespace

TurnKind RR_turnKind(float angle) {
    if (std::fabs(angle) < ANGLE_STRAIGHT) {
        return TurnKind::STRAIGHT;
    }
    if (angle < 0) {
        return angle > -ANGLE_TURN ? TurnKind::RIGHT : angle > -ANGLE_SHARP ? TurnKind::RIGHT_SHARP : TurnKind::BACK;
    }
    return angle < ANGLE_TURN ? TurnKind::LEFT : angle < ANGLE_SHARP ? TurnKind::LEFT_SHARP : TurnKind::BACK;
}

// With RR_routeFindTurns. Follows the way curve by curve. A way over a crossing is a road of its own with a
// junction at either end, and only the first of the two counts. If start and finish are on the same curve, as
// in the circuits, it is there at once: they have no turns.
bool RR_routeTurnsBuild(TrackPath& path, const RoadWalk& walk, const Ground& ground) {
    int finish_dir = 1;
    const int finish_node = RR_roadNodeNearest(walk.roads, walk.track.finish, finish_dir);
    const int finish_road = RR_roadOfNode(walk.roads, finish_node);
    const float finish_t = RR_roadNodeT(walk, walk.track.finish, finish_node, finish_dir);
    NetworkPlace place;
    place.node = RR_roadNodeNearest(walk.roads, walk.track.start, place.dir);
    place.road = RR_roadOfNode(walk.roads, place.node);

    addGate(path, walk, SignKind::START, place.node, place.dir, RR_roadNodeT(walk, walk.track.start, place.node, place.dir), ground);
    float node_length = RR_bezier2LengthRough(walk.curve(place.node, place.dir));
    float dist = 0;
    bool is_over_crossing = false;
    for (std::size_t steps = 0; place.road != finish_road || place.node != finish_node; steps++) {
        if (steps > walk.roads.nodes.size()) {
            return false;
        }
        dist += node_length;
        const NetworkPlace next = RR_roadNodeNext(walk, place);
        if (next.step == place.step) {
            if (next.node == place.node) {
                return false;  // a road that leads nowhere; there the original turns round
            }
            place = next;
            node_length = RR_bezier2LengthRough(walk.curve(place.node, place.dir));
            continue;
        }
        const int junction_node = place.node + place.dir * 2;
        const RoadNode& junction = walk.node(junction_node + place.dir);
        place = next;
        const Bezier2 curve = walk.curve(place.node, place.dir);
        node_length = RR_bezier2LengthRough(curve);
        if (!is_over_crossing) {
            const float from = quarterTurned(RR_bezier2Tangent(curve, 0));
            const float to = quarterTurned(RR_bezier2Tangent(curve, 1));
            RR_turnAdd(path, dist, from, to, sideRoads(path, walk, junction, junction_node, place.node, to, ground));
        }
        is_over_crossing = !is_over_crossing;
    }
    addGate(path, walk, SignKind::FINISH, place.node, place.dir, finish_t, ground);
    return true;
}
