// world.json in a mod's folder: the props and roads that the mod adds to the world. The World Editor writes it, and
// docs/modding.md tells what is in it. All places are in metres, as in WorldMap.
#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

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

struct WorldRoad {
    static constexpr float NARROWEST = 3, WIDEST = 40;

    std::string name;
    std::vector<RoadPoint> points;  // the road goes through all of them
    bool is_loop = false;           // and from the last one to the first
    bool is_race = false;           // it is a track too
    float width = 12;
    LightColor color = {74, 74, 80};
    LightColor line_color = {230, 200, 70};
    MiddleLine middle = MiddleLine::DASHED;
    bool has_edge_lines = true;
};

struct WorldFile {
    static constexpr std::size_t MOST_PROPS = 5000, MOST_ROADS = 100, MOST_POINTS = 500;
    static constexpr float SMALLEST = 0.1f, LARGEST = 10;  // scales
    static constexpr float FARTHEST = 20000;               // metres; the world ends long before
    static constexpr float HIGHEST_LIFT = 200;

    std::vector<WorldProp> props;
    std::vector<WorldRoad> roads;

    bool isEmpty() const { return props.empty() && roads.empty(); }
};

// Safe with files from strangers. Null if something in it is wrong; `error` then says what.
std::optional<WorldFile> readWorld(std::string_view text, std::string& error);
// readWorld() gives the same again: places are kept to the millimetre.
std::string writeWorld(const WorldFile& world);
