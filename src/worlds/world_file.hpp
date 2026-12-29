// world.json in a mod's folder: the props, roads and zones that the mod adds to the world, and what its own models are like. The World Editor writes it, and
// docs/modding.md tells what is in it. All places are in metres, as in WorldMap.
#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/json.hpp"
#include "core/text_id.hpp"
#include "game/core/quat.hpp"
#include "game/core/vec.hpp"
#include "game/object_lights.hpp"

constexpr const char* WORLD_FILE = "world.json";

struct WorldProp {
    TextId model;
    Vec3f position;  // of its foot
    Vec3f turn;      // in degrees: roll, pitch and heading, as RR_eulerToQuat
    Vec3f scale = {1, 1, 1};

    Quat rotation() const;
    void setRotation(const Quat& rotation);
};

struct RoadPoint {
    Vec3f position;  // on the ground
    float lift = 0;  // so much above it the road is there: for ramps and bridges
};

enum class MiddleLine : std::uint8_t { NONE, DASHED, SOLID, DOUBLE };
constexpr int MIDDLE_LINE_COUNT = 4;

// The game's own kinds of road, see road_looks.hpp. AUTOMATIC: the one that comes nearest to the road's width and lines, but a
// road whose colors aren't the usual ones is painted with them.
enum class RoadLook : std::uint8_t {
    AUTOMATIC, PAINTED, TWO_LANES, TWO_LANES_DASHED, THREE_LANES, TURN_LANE, FOUR_LANES, STREET, STREET_DASHED, FOUR_LANE_STREET, FIVE_LANE_STREET, SIX_LANE_STREET,
    DIRT, PLAIN, PLAIN_WITH_EDGES
};
constexpr int ROAD_LOOK_COUNT = 15;

// An end of a road that leaves another one: there its point is on that road's edge.
struct RoadHook {
    static constexpr float SHORTEST = 0, LONGEST = 200, USUAL = 20;

    std::string road;        // the name of one in the same file; empty: one of the game's own
    float straight = USUAL;  // metres that it goes straight on before it may bend
};

struct WorldRoad {
    static constexpr float NARROWEST = 3, WIDEST = 40;
    static constexpr std::size_t LONGEST_NAME = 40;  // bytes

    std::string name;
    std::vector<RoadPoint> points;  // the road goes through all of them
    bool is_loop = false;           // and from the last one to the first
    bool is_race = false;           // it is a track too
    float width = 12;
    RoadLook look = RoadLook::AUTOMATIC;
    std::optional<RoadHook> start_hook, end_hook;  // not of a loop
    // Only of painted roads, but they also choose the automatic look.
    LightColor color = {74, 74, 80};
    LightColor line_color = {230, 200, 70};
    MiddleLine middle = MiddleLine::DASHED;
    bool has_edge_lines = true;
};

enum class ModelShape : std::uint8_t { BOX, POST, NONE };  // NONE: one goes through it
constexpr int MODEL_SHAPE_COUNT = 3;

// A part of a model that turns all the time, such as the blades of a windmill. It is only seen.
struct ModelTurn {
    static constexpr float FASTEST = 3600;  // degrees a second

    std::string part;          // the name of its object in the model's file; it turns around that object's origin
    Vec3f axis = {1, 0, 0};    // of the whole model: x is ahead, y to the left, z up. Any length
    float speed = 90;          // degrees a second; below 0 the other way round
    bool with_wind = false;    // the more wind, the faster; `speed` is that in a storm
};

// One of the mod's own models, for things that stand beside the roads.
struct WorldModel {
    static constexpr float LARGEST = 200;  // metres
    static constexpr std::size_t MOST_TURNS = 32;

    TextId model;
    ModelShape shape = ModelShape::BOX;
    std::optional<Vec3f> size;  // along its x, y and z, in metres. Without it that of the model
    std::vector<ModelTurn> turns;
    Json look;                  // the whole entry: its "lights" and "ignore_lighting" are read by whoever draws it
};

// A place that tells the mods' scripts who rides into it. See game/zones.hpp.
struct WorldZone {
    static constexpr float SMALLEST = 0.5f, LARGEST = 1000;  // metres

    TextId id;       // "my_mod:cow_crossing": the scripts get this name
    Vec3f position;  // the middle of its floor
    float radius = 10, height = 6;
    Json::Object more;  // entries that this version doesn't know
};

struct WorldFile {
    static constexpr std::size_t MOST_PROPS = 5000, MOST_ROADS = 100, MOST_OBJECTS = 500, MOST_ZONES = 500, MOST_POINTS = 500;
    static constexpr float SMALLEST = 0.1f, LARGEST = 10;  // scales
    static constexpr float FARTHEST = 20000;               // metres; the world ends long before
    static constexpr float HIGHEST_LIFT = 200;

    std::vector<WorldProp> props;
    std::vector<WorldRoad> roads;
    std::vector<WorldModel> objects;
    std::vector<WorldZone> zones;
    // Entries that couldn't be understood. The game does without them, and writeWorld() writes them as they were.
    Json::List broken_props, broken_roads, broken_objects, broken_zones;
    Json::Object unknown;

    bool isEmpty() const { return props.empty() && roads.empty() && objects.empty() && zones.empty(); }
};

// Safe with files from strangers. An entry that is wrong is left out, with a line in `problems`. Null if nothing in the file
// can be used.
std::optional<WorldFile> readWorld(std::string_view text, std::vector<std::string>& problems);
// readWorld() gives the same again: places are kept to the millimetre.
std::string writeWorld(const WorldFile& world);
