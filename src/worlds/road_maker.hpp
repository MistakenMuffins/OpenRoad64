// Makes a road from the points that somebody has drawn on the map: a smooth curve through them, that lies on the ground or a
// little above it. Its edges curve down into the ground, so that there are no gaps. It is worked out only from the map and
// the road's own data, and gives exactly the same on every PC, as one rides on it.
#pragma once

#include <array>
#include <vector>

#include "assets/texture.hpp"
#include "assets/track.hpp"
#include "assets/world_map.hpp"
#include "game/race/bezier2.hpp"
#include "world_file.hpp"

// One cut across the road.
struct RoadSection {
    // How the road goes down into the ground on one side.
    struct Side {
        float height = 0;  // of the road's edge
        float run = 0;     // so far out from the edge its foot is
        float foot = 0;    // how high that is
        float meets = 0;   // so far out it goes into the ground, up to `run`
        bool is_bridge = false;  // it ends in the air
    };
    Vec2f middle;
    Vec2f to_left;  // length 1
    float dist = 0;  // from the road's beginning, in metres
    Side left, right;
};

// The four corners that a side has from its edge to its foot: how far out, and how far down.
struct SideCorner {
    float out, down;
};
constexpr std::array<SideCorner, 4> SIDE_CORNERS = {{{0, 0}, {0.35f, 0.12f}, {0.7f, 0.45f}, {1, 1}}};
// The height of a side at that part (0 to 1) of its run.
float sideHeight(const RoadSection::Side& side, float part);

struct RoadShape {
    std::vector<Bezier2> curves;
    std::vector<RoadSection> sections;  // of a loop the last one is the first again
    // Of a road with ends: its first and last sections lie in the ground. So much of the piece up to the next section is
    // above it, from 0 to 1.
    float start_meets = 1, end_meets = 1;
    float half_width = 6;
    float length = 0;
    bool is_loop = false;
};

// Without at least two points in different places there is no road: then it has no sections.
RoadShape shapeRoad(const WorldMap& map, const WorldRoad& road);
// Only the line, for the editor.
std::vector<Bezier2> roadCurves(const WorldRoad& road);

// What is drawn. Its places are from `origin`.
struct RoadMesh {
    std::string mod;         // whose road it is
    std::size_t number = 0;  // in its mod's WorldFile::roads
    Vec3f origin;
    std::vector<Vertex> vertices;
    std::vector<std::uint8_t> colors;  // RGBA
    std::vector<std::uint32_t> indices;
    std::uint32_t road_indices = 0;  // the first ones, with `picture`; the rest is the sides
    Texture picture;                 // of the road itself, made here
    TextId side_picture;             // that of the ground beside it
};
RoadMesh meshOfRoad(const WorldMap& map, const WorldRoad& road, const RoadShape& shape);

// The track over the whole road, for races. Nothing if it is too short.
constexpr float SHORTEST_RACE = 300;  // metres
std::optional<Track> trackOf(const WorldRoad& road, const RoadShape& shape);
