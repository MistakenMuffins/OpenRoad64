// The edges of roads, for others that leave them: of the game's own, found in the ground that is drawn, and of drawn ones.
#pragma once

#include <array>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "assets/world_map.hpp"
#include "game/race/bezier2.hpp"
#include "road_looks.hpp"

struct RoadShape;

// A piece of a road's edge around one place on it.
struct RoadEdge {
    std::vector<Vec3f> line;  // from left to right for whoever leaves the road there
    float at = 0;             // so far along the line the place is, in metres
    bool is_end = false;      // the road stops there, and the line goes straight across it
    RoadLook look = RoadLook::TWO_LANES;  // of the road
    LightColor paint;                     // of a painted one
    std::array<std::uint8_t, 3> light = {198, 198, 195};  // that the ground's corners have there
    float width = 12;

    float length() const;
    // At `along` metres from the line's beginning. Before and behind the line it goes straight on.
    Vec3f pointAt(float along) const;
    float nearestTo(const Vec3f& place) const;  // so far along the line
};

// The nearest one of the game's own roads, not farther away than `reach`.
std::optional<RoadEdge> edgeOfGame(const WorldMap& map, const Vec3f& place, float reach);

// Whether the place is on one of the game's roads, but no pavement.
bool isOnGameRoad(const WorldMap& map, const Vec3f& place);

// A drawn road that is already there.
struct LaidRoad {
    std::string mod;
    std::size_t number = 0;  // in its mod's WorldFile::roads
    std::string name;
    RoadLook look = RoadLook::TWO_LANES;
    LightColor paint;
    std::shared_ptr<const RoadShape> shape;
};
// One of its long edges.
std::optional<RoadEdge> edgeOfRoad(const LaidRoad& road, const Vec3f& place, float reach);
