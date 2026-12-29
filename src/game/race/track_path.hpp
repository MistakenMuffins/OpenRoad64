// A track's path: the way that a race takes through the roads, as one line from the start past the finish.
// It is built once from the road network and the track (RR_pathBuild and what stands around it in the
// decomp's src/ai/path.c, route.c and track_roads.c) and never changes, so all copies of a race share it.
//
// The path is there twice. The nodes are the middle of the road; distances, places and laps are counted
// along them. The segments are the line that a good rider takes, smoother and cutting the corners.
#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

#include "assets/track.hpp"
#include "assets/world_map.hpp"
#include "game/core/quat.hpp"
#include "game/core/random.hpp"
#include "game/physics/ground.hpp"
#include "game/race/bezier2.hpp"
#include "game/race/obstacle.hpp"

// A point of the middle of the road (even numbers), or the control point between two of them (odd ones). The
// small numbers are packed as in RoadNode; left and right are those of somebody who rides along the path.
struct PathNode {
    RoadNodeType type = RoadNodeType::POINT;
    std::uint8_t lanes = 0;
    std::uint16_t flags = 0;
    std::uint8_t left_width = 0;
    std::uint8_t right_width = 0;
    std::uint8_t left_shoulder = 0;
    std::uint8_t right_shoulder = 0;
    Vec2f pos;
};

// A piece of the riders' line: the even ones are the curves of the road, the odd ones join them.
struct PathSeg {
    Bezier2 curve;
    float t_min = 0;   // the part of the curve that counts: the joins take over at both ends
    float t_max = 0;
    float bend_t = 0;  // where it bends most
    float radius = 0;  // of that bend; above 0: to the left
    Vec2f mid;         // the point there
    Vec3f normal;      // of the ground there
    float slope_cos = 0;  // up or down along the path
    float bank_sin = 0;   // sideways
};

// The numbers are the original's.
enum class TurnKind : std::uint8_t { NONE, STRAIGHT, BACK, LEFT, LEFT_SHARP, RIGHT, RIGHT_SHARP };
constexpr int TURN_KIND_COUNT = 7;

// A junction on the way.
struct Turn {
    float dist = 0;   // along the path
    float angle = 0;  // how far to turn; above 0: left
    TurnKind kind = TurnKind::STRAIGHT;
};

// What the race puts up beside the road. The numbers are the original's.
enum class SignKind : std::uint8_t { SIDE_ROAD = 1, START, FINISH };

struct TrackSign {
    SignKind kind = SignKind::SIDE_ROAD;
    Vec3f position;
    Quat rotation;
};

// How high the road is at a place, in metres.
struct RoadLevel {
    float height = 0;
    float gap = 0;  // how far the road has had no ground of its own up to here, as in a jump over a valley
};

struct TrackPath {
    static constexpr int NO_SEG = -1;
    static constexpr int ORIGINAL_ROWS = 5;     // of the grid: 14 riders, three in a row
    static constexpr float ROW_LENGTH = 7;

    std::vector<PathNode> nodes;
    // The last one runs straight on behind the end.
    std::vector<PathSeg> segs;
    // Where each curve begins, by half the number of its first node. The roads of the original's map have no height of their
    // own; this is found by following the ground from the start, so it stays on a bridge and in a tunnel.
    std::vector<RoadLevel> road_levels;
    // Whether each curve, by half the number of its first node, leads over lower ground somewhere: 0 or 1.
    std::vector<std::uint8_t> is_bridge;
    // Where a circuit begins again: the node and the segment that are at the same place as number 0.
    int start = 0;  // 0: it isn't a circuit
    int start_seg = NO_SEG;
    int end = 0;           // the node of the curve with the finish
    float finish_t = 0;    // where on that curve
    float path_length = 0;  // from the start to the finish, once round
    float lap_length = 0;   // of each further lap; 0 without laps
    TrackPlace start_place;
    std::vector<TrackPlace> start_rows;  // the grid's further rows, behind the original's: their middles on the road
    std::vector<Turn> turns;
    std::vector<TrackSign> signs;
    std::vector<Obstacle> found_obstacles;  // as they are met on the way, some twice; for chooseObstacles

    int nodeCount() const { return static_cast<int>(nodes.size()); }
    int lastCurve() const { return nodeCount() - 3; }
    int segCount() const { return static_cast<int>(segs.size()); }
    Bezier2 nodeCurve(int node) const {
        const auto i = static_cast<std::size_t>(node);
        return {nodes[i].pos, nodes[i + 2].pos, nodes[i + 1].pos};
    }
};

// The obstacles that the computer's riders know in this race, by distance. There is room for 191: for each one more a
// random one is forgotten.
std::vector<Obstacle> chooseObstacles(const TrackPath& path, Random random);

// Nothing if the track's roads don't lead from its start to its finish. Needs ConsoleFloats, as the physics.
std::shared_ptr<const TrackPath> buildTrackPath(const Track& track, const Ground& ground);

// --- Moving along the nodes ---

// The node one curve further on or back. In a circuit it goes round; at the last curve RR_pathNodeNext stays.
// RR_pathNodePrev gives -2 before the start of a path that isn't a circuit.
int RR_pathNodeNext(const TrackPath& path, int node);
int RR_pathNodePrev(const TrackPath& path, int node);
// The place that is `dist` away from node `from`, no further than the ends of the path.
void RR_pathPlaceAt(const TrackPath& path, float dist, int from, int& node, float& t);
// On a circuit the way goes on after the end of the first round: in which lap that is, 0 for the first, and how far along the track.
int lapAt(const TrackPath& path, float dist);
float distInLap(const TrackPath& path, float dist);
// How high the road is there, also where there is other ground above or below it.
float roadHeight(const TrackPath& path, const Ground& ground, int node, float t);
// From how high to look down for the ground to put somebody on the road, also on a bridge: see RR_bikePlace.
float roadSearchHeight(const TrackPath& path, const Ground& ground, int node, float t);
// How far beside the place along the curve from that node: 0 to 1, also 1 if it isn't beside it.
float RR_pathNodeT(const TrackPath& path, const TrackPlace& place, int node);

// --- Finding a place ---

// Where the line through `pos` along `dir` crosses the path, looked for from segment `seg` or node `node` on.
// They give back where that is: the segment or node, how far `pos` is to the right of the path, t, the point,
// and in `dir` the path's normal there. False if it isn't near by; some of these may have changed even so.
bool RR_pathCross(const TrackPath& path, const Vec2f& pos, int& seg, float& dist, float& t, Vec2f& out, Vec2f& dir);
bool RR_pathNodesCross(const TrackPath& path, const Vec2f& pos, int& node, float& dist, float& t, Vec2f& out, Vec2f& dir);
// The same, but not before the first curve, also backwards (for who comes the other way), and over more curves
// (for things that stand around).
bool RR_pathNodesCrossAhead(const TrackPath& path, const Vec2f& pos, int& node, float& dist, float& t, Vec2f& out, Vec2f& dir);
bool RR_pathNodesCrossBothWays(const TrackPath& path, const Vec2f& pos, int& node, float& dist, float& t, Vec2f& out, Vec2f& dir);
bool RR_pathNodesCrossFar(const TrackPath& path, const Vec2f& pos, int& node, float& dist, float& t, Vec2f& out, Vec2f& dir);

// The segment that begins at a node.
constexpr int RR_pathSegOfNode(int node) { return node; }

// Which kind of turn an angle is; above 0: left.
TurnKind RR_turnKind(float angle);
