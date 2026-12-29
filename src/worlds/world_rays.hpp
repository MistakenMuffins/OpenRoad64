// Where a ray meets the ground and the buildings that are drawn. Only for the editor and for the look of roads: the
// physics has its own ground.
#pragma once

#include <optional>

#include "assets/world_map.hpp"

// How a triangle's picture and colors lie on the ground, so that they can go on beside it.
struct GroundPicture {
    TextId texture;
    Vec2f from;            // where the values are these
    float u = 0, v = 0;
    std::array<float, 3> color{};
    Vec2f u_way, v_way;    // how much they change in a metre along x and y
    std::array<Vec2f, 3> color_way{};
    std::array<float, 3> darkest{}, brightest{};  // of its corners

    std::array<float, 2> placeAt(const Vec2f& place) const;
    std::array<std::uint8_t, 3> colorAt(const Vec2f& place) const;
};

struct WorldHit {
    float distance = 0;  // in metres
    Vec3f position;
    Vec3f normal;
    const GroundPart* part = nullptr;
    float tile = 8;                                         // how large the part's picture is there, in metres
    std::array<std::uint8_t, 3> color = {255, 255, 255};  // of the ground's corners, there
    std::array<Vertex, 3> corners{};                        // of the triangle, with their places in its cell
    std::array<std::array<float, 3>, 3> corner_colors{};
    Vec3f cell_middle;

    std::optional<GroundPicture> picture() const;  // nothing if it is too steep
};

// The nearest front. `direction`: length 1.
std::optional<WorldHit> meetWorld(const WorldMap& map, const Vec3f& from, const Vec3f& direction, float farthest = 20000);
// What one stands on at a place: the highest that isn't much higher than `z`, else the lowest above. Nothing where no ground is.
std::optional<WorldHit> standsOn(const WorldMap& map, float x, float y, float z);
