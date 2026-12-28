// The road network while a track's path is built from it. From the decomp's src/ai/track_roads.c and the
// first half of route.c. Only for track_path.cpp, track_turns.cpp and start_rows.cpp.
//
// Left out: riding a track backwards (g_race.reverse), which the original never does.
#pragma once

#include <optional>
#include <vector>

#include "game/race/track_path.hpp"

struct RoadWalk {
    const RoadNetwork& roads;
    const Track& track;

    const RoadNode& node(int number) const { return roads.nodes[static_cast<std::size_t>(number)]; }
    int end(int number) const { return roads.ends[static_cast<std::size_t>(number)]; }
    Vec2f pos(int number) const { return {node(number).x, node(number).y}; }
    // The curve from a node on, along the road (dir 1) or against it (-1).
    Bezier2 curve(int number, int dir) const { return {pos(number), pos(number + dir * 2), pos(number + dir)}; }
};

constexpr int NO_ROAD = -1;

// A place on the network and the way it is ridden.
struct NetworkPlace {
    int road = 0;  // the number of its first end
    int node = 0;
    int dir = 1;
    int step = 0;  // how many junctions were passed
    bool operator==(const NetworkPlace&) const = default;
};

// The road a node is on, as the number of its first end.
int RR_roadOfNode(const RoadNetwork& roads, int node);
// The node nearest to a place; `dir` is 1 if the place's heading goes along the road, else -1.
int RR_roadNodeNearest(const RoadNetwork& roads, const TrackPlace& place, int& dir);
// How far beside the place along a curve, as RR_pathNodeT.
float RR_roadNodeT(const RoadWalk& walk, const TrackPlace& place, int node, int dir);
float curveT(const Bezier2& curve, const TrackPlace& place);
// The road end that the track goes to at a junction, or NO_ROAD.
int RR_junctionNext(const Track& track, int step, const RoadNode& junction);
// One curve on, over junctions too.
NetworkPlace RR_roadNodeNext(const RoadWalk& walk, const NetworkPlace& from);

// Fills in the path's turns and signs (track_turns.cpp). False if the way never gets to the finish.
bool RR_routeTurnsBuild(TrackPath& path, const RoadWalk& walk, const Ground& ground);

// Fills in the path's start_rows, needs its lengths (start_rows.cpp). They end where the roads do.
void buildStartRows(TrackPath& path, const RoadWalk& walk);
