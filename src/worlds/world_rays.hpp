// Where a ray meets the ground and the buildings that are drawn. Only for the editor and for the look of roads: the
// physics has its own ground.
#pragma once

#include <optional>

#include "assets/world_map.hpp"

struct WorldHit {
    float distance = 0;  // in metres
    Vec3f position;
    Vec3f normal;
    const GroundPart* part = nullptr;
    float tile = 8;                                         // how large the part's picture is there, in metres
    std::array<std::uint8_t, 3> color = {255, 255, 255};  // of the ground's corners, there
};

// The nearest front. `direction`: length 1.
std::optional<WorldHit> meetWorld(const WorldMap& map, const Vec3f& from, const Vec3f& direction, float farthest = 20000);
// What one stands on at a place: the highest that isn't much higher than `z`, else the lowest above. Nothing where no ground is.
std::optional<WorldHit> standsOn(const WorldMap& map, float x, float y, float z);
