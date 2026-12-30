// The world that all races take place in: a square grid of cells with the ground and everything that
// stands on it, the roads, and the places of things to pick up. x is east, y north, z up; the middle
// of the world is 0, 0. Lengths are in metres, except where it says ground units: a quarter of a
// metre, which the original's physics uses to look for the ground.
//
// All numbers that the physics needs are exactly the original's; none is rounded.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <vector>

#include "core/text_id.hpp"
#include "game/core/vec.hpp"
#include "game/zones.hpp"
#include "model.hpp"
#include "rom_data.hpp"

constexpr int GROUND_UNITS_PER_METRE = 4;

// What the ground or a building is made of. The numbers are the original's.
enum class Surface : std::uint8_t {
    NONE,
    BUILDING,
    FENCE_BRICK,  // also stone and cement
    FENCE_METAL,  // guard rails
    FENCE_WOOD,
    ROAD,  // also pavements
    SHOULDER_DIRT,
    SHOULDER_GRASS,
    SHOULDER_ROCK,
    DIRT,
    GRASS,
    ROCK,
    TREES,  // a wall of trees
    WATER,
    DIRT_ROAD,
};
constexpr int SURFACE_COUNT = 15;

// --- What is drawn ---

struct GroundPart {
    TextId texture;  // names nothing for the few without one: then only the colours count
    Surface surface = Surface::NONE;
    std::uint32_t first_index = 0;
    std::uint32_t index_count = 0;
};

// Triangles of one cell. Its colour is the texture's times that of the vertices. The original draws
// the parts in this order, the see-through ones without looking at what is nearer.
struct GroundMesh {
    std::vector<Vertex> vertices;       // from the cell's middle; the normals are ours, the original has none
    std::vector<std::uint8_t> colors;   // red, green, blue and alpha (always 255) of each vertex
    std::vector<std::uint32_t> indices;  // three for each triangle, counterclockwise seen from the front
    std::vector<GroundPart> parts;
};

// --- What stands on it ---

enum class ObjectGroup : std::uint8_t { ANIMALS, TREES, SIGNS, ROADSIDE, LARGE, VEHICLES };

// A kind of thing beside or on the road, and how it collides. SceneryItem::kind is its number.
struct ObjectKind {
    TextId model;
    ObjectGroup group = ObjectGroup::ANIMALS;
    bool is_box = false;      // else an upright post with a round base
    bool is_pickup = false;   // not solid
    int width_cm = 0;         // whole numbers, as in the original: it calculates with these
    int depth_cm = 0;
    int height_cm = 0;
    Vec3f box_foot = {};         // the middle of the box's floor, from the thing's own place, in metres. Only mods' own models have one
    float speed_scale = 1;    // of a vehicle, from its file in objects
    // None of the original's: a model that never stands beside a road, such as a rider or a bike. Only for moving objects.
    bool only_moves = false;

    // How high above its own place its lowest point is, in metres: less than 0 for a rider, whose place is his middle.
    float floor() const { return only_moves ? box_foot.z : 0; }
};

// Something that never moves, nor do its parts.
struct SceneryItem {
    TextId model;
    int kind = 0;               // in WorldMap::object_kinds
    bool faces_camera = false;  // trees: always turned to the camera about the z axis; `rotation` isn't used
    // False if it stands in a neighbour cell and only reaches into this one. Then it is in that cell's
    // list too: draw only those that are here.
    bool is_here = true;
    Vec3f position;
    Quat rotation;
    Vec3f scale = {1, 1, 1};  // the original's are all as large as their models; others are in worlds of mods
    float radius = 0;  // how far the computer's riders keep away
    float height = 0;  // of a post; boxes have the kind's
};

// --- What the physics needs ---

// A corner of the ground: x and y in ground units from the cell's middle, z in half ground units. The original's are whole
// numbers, but the roads of mods need finer ones.
struct GroundCorner {
    float x = 0, y = 0, z = 0;
    std::array<std::uint8_t, 3> color{};  // what stands there is lit by it
};

// Triangles of the same kind, in the order in which the original looks at them.
struct GroundGroup {
    Surface surface = Surface::NONE;
    std::uint32_t first_triangle = 0;
    std::uint32_t triangle_count = 0;
    // Only for the roads that mods add, which are numbered from 1; 0: the original's ground. What is below a covering one
    // isn't there for the physics: neither the original's ground nor roads with lower numbers.
    int road = 0;
    bool covers = false;
};

// From this corner on, a cell's corners are those of a road that a mod has added.
struct RoadCorners {
    std::uint32_t first = 0;
    int road = 0;
};

enum class WallKind : std::uint8_t {
    SHEET,  // upright above the line from a to b, without thickness
    BOX,    // the same, with thickness
    TRIANGLE,
};

struct Wall {
    WallKind kind = WallKind::SHEET;
    Vec3f a, b, c;  // places in the world; c only for a triangle
    float height = 0;
    float thickness = 0;
};

// A part of one of the cell's lists.
struct ListPart {
    std::uint32_t first = 0;
    std::uint32_t count = 0;
};

// What a bike in this square of a cell can touch.
struct CellSquare {
    ListPart ground;   // in WorldCell::ground_groups. The square's triangles, or if the original has no
                       // list for it, those that it takes instead
    ListPart walls;    // in WorldCell::wall_numbers: first sheets, then boxes, then triangles
    ListPart scenery;  // in WorldCell::scenery_numbers
};

struct WorldCell {
    static constexpr int SQUARES = 8;  // each way

    static constexpr int NO_AREA = -1;

    bool exists = false;  // false: nothing at all here
    // Cells that touch each other have the same number: the island is one area, and each arena in the
    // air beside it another. A race only shows and needs its own.
    int area = NO_AREA;
    Vec3f middle;         // in the world; z is 0
    GroundMesh mesh;
    Vec3f lowest, highest;  // the corners of the box around the mesh, from the middle
    std::vector<SceneryItem> scenery;

    // For the physics. The ground has more triangles here than in the mesh: some are never drawn.
    std::vector<GroundCorner> ground_corners;
    // Numbers of corners, clockwise seen from above, in the order of the original's calculations.
    std::vector<std::array<std::uint32_t, 3>> ground_triangles;
    std::vector<GroundGroup> ground_groups;
    std::vector<RoadCorners> road_corners;  // in their order; the original has none
    std::vector<Wall> walls;
    std::vector<std::uint32_t> wall_numbers;
    std::vector<std::uint32_t> scenery_numbers;
    std::vector<CellSquare> squares;  // number x * SQUARES + y, from the south-west corner

    const CellSquare& square(int x, int y) const { return squares[static_cast<std::size_t>(x) * SQUARES + y]; }
};

// --- Roads ---

enum class RoadNodeType : std::uint8_t {
    POINT = 1,      // where two curves meet
    ROAD_START,     // a road's first point
    ROAD_END,       // and its last
    CONTROL_POINT,  // between two points: bends the curve from one to the other (quadratic Bezier)
    JUNCTION,       // before the first and after the last point of each road
};

// The numbers of nodes and road ends are the original's. The small numbers are kept packed as they
// are there, since the original also adds and swaps them that way; the functions below unpack them.
struct RoadNode {
    static constexpr int NO_PLACING = 0x2;       // nobody is put back or placed here
    static constexpr int BLOCKED_RIGHT = 0x8;    // something to ride round beyond the right shoulder
    static constexpr int BLOCKED_LEFT = 0x10;
    static constexpr int EXTRA_LANE = 0x80;      // in `lanes`

    RoadNodeType type = RoadNodeType::POINT;
    std::uint8_t lanes = 0;
    std::uint16_t flags = 0;
    std::uint8_t left_width = 0;
    std::uint8_t right_width = 0;
    std::uint8_t left_shoulder = 0;
    std::uint8_t right_shoulder = 0;
    float x = 0, y = 0;
    // At a JUNCTION, where only this counts: the ends of the roads that begin here, as numbers in
    // RoadNetwork::ends.
    std::vector<int> next_roads;
};

// From the middle to the edge, in metres.
constexpr float roadWidth(std::uint8_t width) { return static_cast<float>(width) * 0.15f; }
// A shoulder has an inner band and a wilder one further out.
constexpr float innerShoulder(std::uint8_t shoulder) { return static_cast<float>(shoulder & 0x1F) * 0.3f; }
constexpr float outerShoulder(std::uint8_t shoulder) { return static_cast<float>(shoulder >> 5); }
constexpr int lanesRight(std::uint8_t lanes) { return (lanes & 7) + 1; }
constexpr int lanesLeft(std::uint8_t lanes) { return (lanes >> 3 & 7) + 1; }

struct RoadNetwork {
    std::vector<RoadNode> nodes;
    std::vector<int> ends;  // two for each road: its first and its last node
};

// The numbers are the original's.
enum class PickupKind : std::uint8_t {
    DOUBLE_DAMAGE = 1,
    QUAD_DAMAGE,
    REPAIR,
    SPIKED_CLUB,
    LEAD_PIPE,
    BASEBALL_BAT,
    BATON,
    HAMMER,
    POOL_CUE,
    PIPE_WRENCH,
    BANANA,
    CATTLE_PROD,
    TAZER,
    MACE_SPRAY,
    NUNCHAKU,
    CHAIN,
};
constexpr int PICKUP_KIND_COUNT = 16;  // from 1 on

// A place where something to pick up may lie. A race uses those near its track.
struct PickupPlace {
    PickupKind kind = PickupKind::REPAIR;
    Vec3f position;
};

struct WorldMap {
    int width = 0;      // cells each way
    int cell_size = 0;  // in ground units
    std::vector<WorldCell> cells;  // width * width; number x * width + y, from the south-west corner
    std::vector<ObjectKind> object_kinds;
    RoadNetwork roads;
    std::vector<PickupPlace> pickup_places;
    std::vector<Zone> zones;  // only from mods
    std::uint32_t added = 0;  // a checksum of what mods have added; 0: it is the original's

    const WorldCell& cell(int x, int y) const { return cells[static_cast<std::size_t>(x) * width + y]; }
    // The area of the cell at a place in metres, such as a track's start. NO_AREA where nothing is.
    int areaAt(float x, float y) const;
};

// Numbers the areas of all cells, the first one it meets with 0.
void findAreas(WorldMap& world);

// --- The conversion. All of these throw DamagedData ---

// Gives the ground's texture with this number, or null.
using GroundTextures = std::function<const Texture*(int number)>;

// A cell's own file. Scenery comes from another one.
WorldCell convertCell(RomBytes file, const GroundTextures& textures);
// The ground is made of many small pieces, each with its own vertices. Where some are at the same place this gives them
// one normal, so that the light doesn't show the seams.
void joinNormals(WorldMap& world);
void addScenery(WorldCell& cell, RomBytes file, const std::vector<ObjectKind>& kinds);
std::vector<ObjectKind> convertObjectKinds(RomBytes file);
RoadNetwork convertRoads(RomBytes file);
std::vector<PickupPlace> convertPickupPlaces(RomBytes file);
