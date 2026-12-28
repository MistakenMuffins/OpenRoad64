#include "lamp_tiles.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

#include "vectors.hpp"

namespace {

constexpr float MARGIN = 0.01f;  // of the picture's half: a pixel at the edge of a triangle may count as a place just beside it

// From -1 to 1 across the picture, y down. Nothing at first.
struct Bounds {
    float left = 2, top = 2, right = -2, bottom = -2;
    void add(float x, float y) {
        left = std::min(left, x), right = std::max(right, x);
        top = std::min(top, y), bottom = std::max(bottom, y);
    }
};

struct OnScreen {
    float x, y;
    float ahead;  // metres; what is on the screen is x / ahead and y / ahead
};

OnScreen onScreen(const GpuView& view, const Vec3f& from_eye) {
    return {dot(from_eye, {view.right_x, view.right_y, view.right_z}) * view.zoom_x, -dot(from_eye, {view.up_x, view.up_y, view.up_z}) * view.zoom_y,
            dot(from_eye, {view.ahead_x, view.ahead_y, view.ahead_z})};
}

// What a body without dents, with these corners, covers at the most. A part behind the camera is cut off.
Bounds boundsOf(const GpuView& view, std::span<const Vec3f> corners) {
    Bounds bounds;
    for (std::size_t i = 0; i < corners.size(); i++) {
        const OnScreen a = onScreen(view, corners[i]);
        if (a.ahead >= view.near_limit) {
            bounds.add(a.x / a.ahead, a.y / a.ahead);
        }
        for (std::size_t j = 0; j < i; j++) {
            const OnScreen b = onScreen(view, corners[j]);
            if ((a.ahead >= view.near_limit) != (b.ahead >= view.near_limit)) {
                const float part = (view.near_limit - a.ahead) / (b.ahead - a.ahead);
                bounds.add(std::lerp(a.x, b.x, part) / view.near_limit, std::lerp(a.y, b.y, part) / view.near_limit);
            }
        }
    }
    return bounds;
}

Vec3f plus(const Vec3f& a, const Vec3f& b, float times) { return {a.x + b.x * times, a.y + b.y * times, a.z + b.z * times}; }

// Around the cone in which the lamp lights things.
Bounds coneBounds(const GpuView& view, const GpuLight& lamp, const Vec3f& place) {
    constexpr float NARROW = 0.5f;  // the cosine up to which a pyramid around the cone is smaller than a cube around all that it can reach
    const Vec3f to = {lamp.to_x, lamp.to_y, lamp.to_z};
    const Vec3f right = normalized(cross(to, std::abs(to.z) < 0.9f ? Vec3f{0, 0, 1} : Vec3f{1, 0, 0}), {1, 0, 0});
    const Vec3f up = cross(right, to);
    const bool is_narrow = lamp.edge >= NARROW;
    const float half = is_narrow ? lamp.reach * std::sqrt(1 - std::min(lamp.edge * lamp.edge, 1.0f)) / lamp.edge : lamp.reach;
    std::vector<Vec3f> corners;
    corners.reserve(8);
    if (is_narrow) {
        corners.push_back(place);
    }
    for (const float along : {-lamp.reach, lamp.reach}) {
        if (is_narrow && along < 0) {
            continue;
        }
        for (const float x : {-half, half}) {
            for (const float y : {-half, half}) {
                corners.push_back(plus(plus(plus(place, to, along), right, x), up, y));
            }
        }
    }
    return boundsOf(view, corners);
}

// Around the rays that go through the puddle on its floor, as far as they give light: see poolsAt() in lamps.glsl.
Bounds poolBounds(const GpuView& view, const GpuLight& lamp, const Vec3f& place) {
    const Vec3f along = {lamp.pool_along_x, lamp.pool_along_y, lamp.pool_along_z};
    const Vec3f up = {lamp.pool_up_x, lamp.pool_up_y, lamp.pool_up_z};
    const Vec3f right = cross(along, up);
    std::array<Vec3f, 5> corners = {place};
    std::size_t count = 1;
    for (const float x : {-lamp.pool_half_width, lamp.pool_half_width}) {
        for (const float y : {-lamp.pool_half_length, lamp.pool_half_length}) {
            const Vec3f on_floor = plus(plus(plus({0, 0, 0}, along, lamp.pool_ahead + y), right, x), up, -lamp.pool_height);
            corners[count++] = plus(place, on_floor, POOL_DEEPEST);
        }
    }
    return boundsOf(view, corners);
}

void add(LampTiles& tiles, const Bounds& bounds, std::uint64_t LampTile::* lamps, std::uint64_t bit) {
    if (bounds.left > bounds.right) {
        return;  // all of it is behind the camera
    }
    const auto tileOf = [](float at, std::uint32_t count) { return static_cast<int>(std::floor(std::clamp((at + 1) / 2, -1.0f, 2.0f) * static_cast<float>(count))); };
    const int left = std::max(tileOf(bounds.left - MARGIN, LAMP_TILES_ACROSS), 0), right = std::min(tileOf(bounds.right + MARGIN, LAMP_TILES_ACROSS), static_cast<int>(LAMP_TILES_ACROSS) - 1);
    const int top = std::max(tileOf(bounds.top - MARGIN, LAMP_TILES_DOWN), 0), bottom = std::min(tileOf(bounds.bottom + MARGIN, LAMP_TILES_DOWN), static_cast<int>(LAMP_TILES_DOWN) - 1);
    for (int y = top; y <= bottom; y++) {
        for (int x = left; x <= right; x++) {
            tiles[static_cast<std::size_t>(y) * LAMP_TILES_ACROSS + static_cast<std::size_t>(x)].*lamps |= bit;
        }
    }
}

}  // namespace

void fillLampTiles(const GpuView& view, std::span<const GpuLight> lamps, LampTiles& tiles) {
    tiles.fill({});
    for (std::size_t i = 0; i < lamps.size(); i++) {
        const GpuLight& lamp = lamps[i];
        const Vec3f place = {static_cast<float>(lamp.cell_x - view.eye_cell_x) * CELL_SIZE + (lamp.x - view.eye_x), static_cast<float>(lamp.cell_y - view.eye_cell_y) * CELL_SIZE + (lamp.y - view.eye_y),
                             static_cast<float>(lamp.cell_z - view.eye_cell_z) * CELL_SIZE + (lamp.z - view.eye_z)};
        const std::uint64_t bit = std::uint64_t(1) << i;
        if (lamp.brightness > 0) {
            add(tiles, coneBounds(view, lamp, place), &LampTile::surfaces, bit);
        }
        if (lamp.pool > 0) {
            add(tiles, poolBounds(view, lamp, place), &LampTile::pools, bit);
        }
    }
}
