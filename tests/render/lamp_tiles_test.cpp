// Does every place that a lamp lights lie in a tile that knows the lamp? Many random cameras, lamps and places, worked out as lamps.glsl does.
#include "lamp_tiles.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <random>
#include <vector>

#include "../check_test.hpp"
#include "vectors.hpp"

namespace {

Vec3f ahead(const GpuView& view) { return {view.ahead_x, view.ahead_y, view.ahead_z}; }

const LampTile* tileOf(const GpuView& view, const LampTiles& tiles, const Vec3f& place) {
    const float away = dot(place, ahead(view));
    if (away < view.near_limit) {
        return nullptr;
    }
    const float x = (dot(place, {view.right_x, view.right_y, view.right_z}) * view.zoom_x / away + 1) / 2;
    const float y = (1 - dot(place, {view.up_x, view.up_y, view.up_z}) * view.zoom_y / away) / 2;
    if (x < 0 || x >= 1 || y < 0 || y >= 1) {
        return nullptr;
    }
    return &tiles[static_cast<std::size_t>(y * LAMP_TILES_DOWN) * LAMP_TILES_ACROSS + static_cast<std::size_t>(x * LAMP_TILES_ACROSS)];
}

bool lightsSurface(const GpuLight& lamp, const Vec3f& from_lamp) {
    const float away = std::sqrt(dot(from_lamp, from_lamp));
    return away < lamp.reach && dot(from_lamp, {lamp.to_x, lamp.to_y, lamp.to_z}) / away > lamp.edge;
}

bool hasPuddle(const GpuLight& lamp, const Vec3f& from_lamp) {
    const Vec3f along = {lamp.pool_along_x, lamp.pool_along_y, lamp.pool_along_z}, up = {lamp.pool_up_x, lamp.pool_up_y, lamp.pool_up_z};
    const float to_floor = lamp.pool_height / -dot(from_lamp, up);
    if (!(to_floor > 1 / POOL_DEEPEST)) {
        return false;
    }
    const Vec3f on_floor = {from_lamp.x * to_floor, from_lamp.y * to_floor, from_lamp.z * to_floor};
    return std::abs(dot(on_floor, cross(along, up))) < lamp.pool_half_width && std::abs(dot(on_floor, along) - lamp.pool_ahead) < lamp.pool_half_length;
}

}  // namespace

int main() {
    std::mt19937 random(64);
    const auto between = [&](float low, float high) { return std::uniform_real_distribution(low, high)(random); };
    const auto way = [&] { return normalized({between(-1, 1), between(-1, 1), between(-1, 1)}, {1, 0, 0}); };
    int lit = 0, puddles = 0, missed = 0;
    std::uint64_t known = 0, all = 0;
    for (int round = 0; round < 400; round++) {
        GpuView view = {};
        const Vec3f to = way(), right = normalized(cross(to, {0, 0, 1}), {1, 0, 0}), up = cross(right, to);
        view.ahead_x = to.x, view.ahead_y = to.y, view.ahead_z = to.z;
        view.right_x = right.x, view.right_y = right.y, view.right_z = right.z;
        view.up_x = up.x, view.up_y = up.y, view.up_z = up.z;
        view.zoom_y = between(0.8f, 2.5f), view.zoom_x = view.zoom_y * between(0.4f, 1);
        view.near_limit = 0.1f;
        view.eye_x = between(0, CELL_SIZE), view.eye_y = between(0, CELL_SIZE), view.eye_z = between(0, CELL_SIZE);
        std::vector<GpuLight> lamps(MOST_LIGHTS);
        std::vector<Vec3f> places;  // from the camera
        for (GpuLight& lamp : lamps) {
            const Vec3f place = {between(-60, 60), between(-60, 60), between(-15, 15)};
            lamp.x = view.eye_x + place.x, lamp.y = view.eye_y + place.y, lamp.z = view.eye_z + place.z;
            const Vec3f shines = way(), along = way();
            const Vec3f floor_up = normalized(cross(cross(along, {0, 0, 1}), along), {0, 0, 1});
            lamp.to_x = shines.x, lamp.to_y = shines.y, lamp.to_z = shines.z;
            lamp.reach = between(2, 40), lamp.edge = std::cos(between(5, 89) * 3.14159265f / 180);
            lamp.brightness = lamp.pool = 1;
            lamp.pool_along_x = along.x, lamp.pool_along_y = along.y, lamp.pool_along_z = along.z;
            lamp.pool_up_x = floor_up.x, lamp.pool_up_y = floor_up.y, lamp.pool_up_z = floor_up.z;
            lamp.pool_ahead = between(0, 10), lamp.pool_half_width = between(0.5f, 6), lamp.pool_half_length = between(0.5f, 8), lamp.pool_height = between(0.4f, 8);
            places.push_back(place);
        }
        LampTiles tiles;
        fillLampTiles(view, lamps, tiles);
        for (const LampTile& tile : tiles) {
            for (std::size_t i = 0; i < LAMP_TILE_PART; i++) {
                known += static_cast<std::uint64_t>(std::popcount(tile.surfaces[i]) + std::popcount(tile.pools[i]));
            }
            all += 2 * MOST_LIGHTS;
        }
        for (int i = 0; i < 3000; i++) {
            const std::size_t number = static_cast<std::size_t>(i) % MOST_LIGHTS;
            const float size = between(1, 40);
            const Vec3f from_lamp = {between(-size, size), between(-size, size), between(-size, size)};
            const Vec3f place = {places[number].x + from_lamp.x, places[number].y + from_lamp.y, places[number].z + from_lamp.z};
            const LampTile* const tile = tileOf(view, tiles, place);
            if (tile == nullptr) {
                continue;
            }
            const auto knows = [number](const LampBits& bits) { return (bits[number / 32] >> (number % 32) & 1) != 0; };
            const bool is_lit = lightsSurface(lamps[number], from_lamp), has_puddle = hasPuddle(lamps[number], from_lamp);
            lit += is_lit, puddles += has_puddle;
            missed += (is_lit && !knows(tile->surfaces)) + (has_puddle && !knows(tile->pools));
        }
    }
    std::printf("      %d lit places, %d in puddles, %d missed; a tile knows %.0f%% of the lamps\n", lit, puddles, missed, 100.0 * static_cast<double>(known) / static_cast<double>(all));
    expect(lit > 10000 && puddles > 5000, "many places have light");
    expect(missed == 0, "and their tiles know the lamps that give it");
    return finishTest("lamp_tiles_test");
}
