#include "lamp_tiles.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

#include "vectors.hpp"

namespace {

constexpr float MARGIN = 0.01f;  // of the picture's half: a pixel at the edge of a triangle may count as a place just beside it

// What a lamp may cover, from -1 to 1 across the picture, y down: a shape without dents, given by points. All of its corners
// are among them.
struct Shape {
    std::array<Vec2f, 24> points;  // 8 corners, and at most 16 places where the lines between them meet the near limit
    std::size_t count = 0;
    void add(float x, float y) { points[count++] = {x, y}; }
};

struct OnScreen {
    float x, y;
    float ahead;  // metres; what is on the screen is x / ahead and y / ahead
};

OnScreen onScreen(const GpuView& view, const Vec3f& from_eye) {
    return {dot(from_eye, {view.right_x, view.right_y, view.right_z}) * view.zoom_x, -dot(from_eye, {view.up_x, view.up_y, view.up_z}) * view.zoom_y,
            dot(from_eye, {view.ahead_x, view.ahead_y, view.ahead_z})};
}

// What a body without dents, with at most 8 corners, covers. A part behind the camera is cut off.
Shape shapeOf(const GpuView& view, std::span<const Vec3f> corners) {
    Shape shape;
    for (std::size_t i = 0; i < corners.size(); i++) {
        const OnScreen a = onScreen(view, corners[i]);
        if (a.ahead >= view.near_limit) {
            shape.add(a.x / a.ahead, a.y / a.ahead);
        }
        for (std::size_t j = 0; j < i; j++) {
            const OnScreen b = onScreen(view, corners[j]);
            if ((a.ahead >= view.near_limit) != (b.ahead >= view.near_limit)) {
                const float part = (view.near_limit - a.ahead) / (b.ahead - a.ahead);
                shape.add(std::lerp(a.x, b.x, part) / view.near_limit, std::lerp(a.y, b.y, part) / view.near_limit);
            }
        }
    }
    return shape;
}

Vec3f plus(const Vec3f& a, const Vec3f& b, float times) { return {a.x + b.x * times, a.y + b.y * times, a.z + b.z * times}; }

// Around the cone in which the lamp lights things.
Shape coneShape(const GpuView& view, const GpuLight& lamp, const Vec3f& place) {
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
    return shapeOf(view, corners);
}

// Around the rays that go through the puddle on its floor, as far as they give light: see poolsAt() in lamps.glsl.
Shape poolShape(const GpuView& view, const GpuLight& lamp, const Vec3f& place) {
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
    return shapeOf(view, corners);
}

// The tiles that the shape touches, row by row. The two ends of a shape without dents in a row lie on lines between its points.
void add(LampTiles& tiles, const Shape& shape, std::uint64_t LampTile::* lamps, std::uint64_t bit) {
    constexpr int ACROSS = static_cast<int>(LAMP_TILES_ACROSS), DOWN = static_cast<int>(LAMP_TILES_DOWN);
    const auto tileOf = [](float at, int count) { return static_cast<int>(std::floor(std::clamp((at + 1) / 2, -1.0f, 2.0f) * static_cast<float>(count))); };
    struct Row {
        float left = 2, right = -2;
    };
    std::array<Row, LAMP_TILES_DOWN> rows;
    for (std::size_t i = 0; i < shape.count; i++) {
        for (std::size_t j = 0; j <= i; j++) {
            const auto [high, low] = std::minmax(shape.points[i], shape.points[j], [](const Vec2f& a, const Vec2f& b) { return a.y < b.y; });
            const float down = low.y - high.y;
            const int last = std::min(tileOf(low.y + MARGIN, DOWN), DOWN - 1);
            for (int y = std::max(tileOf(high.y - MARGIN, DOWN), 0); y <= last; y++) {
                const float top = static_cast<float>(y) * 2 / DOWN - 1 - MARGIN, bottom = static_cast<float>(y + 1) * 2 / DOWN - 1 + MARGIN;
                const float from = top > high.y && down > 0 ? std::lerp(high.x, low.x, (top - high.y) / down) : high.x;
                const float to = bottom < low.y && down > 0 ? std::lerp(high.x, low.x, (bottom - high.y) / down) : low.x;
                Row& row = rows[static_cast<std::size_t>(y)];
                row.left = std::min({row.left, from, to});
                row.right = std::max({row.right, from, to});
            }
        }
    }
    for (int y = 0; y < DOWN; y++) {
        const Row& row = rows[static_cast<std::size_t>(y)];
        const int right = std::min(tileOf(row.right + MARGIN, ACROSS), ACROSS - 1);
        for (int x = std::max(tileOf(row.left - MARGIN, ACROSS), 0); x <= right; x++) {
            tiles[static_cast<std::size_t>(y * ACROSS + x)].*lamps |= bit;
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
            add(tiles, coneShape(view, lamp, place), &LampTile::surfaces, bit);
        }
        if (lamp.pool > 0) {
            add(tiles, poolShape(view, lamp, place), &LampTile::pools, bit);
        }
    }
}
