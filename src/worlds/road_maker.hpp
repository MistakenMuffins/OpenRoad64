// Makes a road from the points that somebody has drawn on the map: a smooth curve through them, that lies on the ground or a
// little above it. Its edges curve down into the ground, so that there are no gaps. It is worked out only from the map and
// the road's own data, and gives exactly the same on every PC, as one rides on it.
#pragma once

#include <array>
#include <span>
#include <vector>

#include "assets/texture.hpp"
#include "assets/track.hpp"
#include "assets/world_map.hpp"
#include "game/race/bezier2.hpp"
#include "road_edges.hpp"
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

// One cut across what is ridden on, as it is drawn and as the physics gets it. Its corners go from left to right.
struct RoadRow {
    std::vector<Vec3f> across;  // at least two
    RoadSection::Side left, right;
    Vec2f left_out, right_out;  // which way its sides go, 1 long
    float dist = 0;             // as RoadSection::dist
};

// Where it leaves another road. Everything as seen by somebody who leaves that one; see road_mouth.hpp.
struct RoadMouth {
    Vec2f place, out;            // in the middle of the old edge, and the way from there
    float depth = 0;             // to where the road itself begins
    bool is_end = false;         // it goes on where the other road stops
    RoadLook onto = RoadLook::TWO_LANES;
    LightColor onto_paint;
    std::array<std::uint8_t, 3> light{};
    std::vector<RoadRow> rows;   // from the old edge on; the road's own first section is the next one
    std::vector<Vec3f> rim;      // a little inside of the old road, for the wheels
    std::vector<std::vector<Vec3f>> over;  // what hides the old road's edge line: rows farther and farther inside of it
    std::vector<std::array<Vec2f, 2>> left_line, right_line;  // the strips with the new edge lines: their outer and inner sides
};

struct RoadShape {
    std::vector<Bezier2> curves;
    std::vector<RoadSection> sections;  // of a loop the last one is the first again
    std::optional<RoadMouth> start_mouth, end_mouth;
    // Of a road with free ends: its first and last sections lie in the ground. So much of the piece up to the next section is
    // above it, from 0 to 1.
    float start_meets = 1, end_meets = 1;
    float half_width = 6;
    float length = 0;
    bool is_loop = false;
    Surface surface = Surface::ROAD;
};

// `laid`: the drawn roads that are there already, for hooks onto them. Without at least two points in different places there
// is no road: then it has no sections.
RoadShape shapeRoad(const WorldMap& map, const WorldRoad& road, std::span<const LaidRoad> laid = {});
// The edge that this hook at `place` belongs to, if it is still there.
std::optional<RoadEdge> edgeOfHook(const WorldMap& map, const RoadHook& hook, const Vec3f& place, std::span<const LaidRoad> laid);

// All of the shape from its beginning to its end, with the mouths, in the road's own direction.
std::vector<RoadRow> rowsOf(const RoadShape& shape);
RoadRow rowOf(const RoadSection& section, float half_width);

// The triangles between two rows, of numbers in the first (from 0) and in the second (from 0, `is_second`), clockwise as seen
// from above.
struct RowCorner {
    std::uint32_t number = 0;
    bool is_second = false;
};
std::vector<std::array<RowCorner, 3>> trianglesBetween(std::size_t first, std::size_t second);

// What is drawn. Its places are from `origin`.
struct RoadMesh {
    struct Part {
        std::uint32_t first_index = 0, index_count = 0;
        TextId picture;        // of the game; none: `painted`
        Texture painted;       // made here
        bool is_road = false;  // else it is a side
    };
    std::string mod;         // whose road it is
    std::size_t number = 0;  // in its mod's WorldFile::roads
    std::vector<Bezier2> curves;  // its line
    Vec3f origin;
    std::vector<Vertex> vertices;
    std::vector<std::uint8_t> colors;  // RGBA
    std::vector<std::uint32_t> indices;
    std::vector<Part> parts;
};
RoadMesh meshOfRoad(const WorldMap& map, const WorldRoad& road, const RoadShape& shape);

// How wide a drawn road is and how many lanes it has, for those who find their way on it.
RoadNode nodeOfWidth(float width);

// The track over the whole road, for races. Nothing if it is too short.
constexpr float SHORTEST_RACE = 300;  // metres
std::optional<Track> trackOf(const WorldRoad& road, const RoadShape& shape);
