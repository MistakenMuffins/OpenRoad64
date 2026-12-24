// Draws every model, texture and sprite with its number, to see that the conversion is right and to
// find names: asset_sheets ROM FOLDER. The folder gets BMP pictures. They show the original's art, so
// they stay on your own PC.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <format>
#include <limits>
#include <string>

#include "assets/assets.hpp"
#include "debug/log.hpp"
#include "read_file.hpp"

namespace {

struct Color {
    float red = 0, green = 0, blue = 0;
};
constexpr Color BACKGROUND = {96, 112, 136};

class Picture {
public:
    Picture(int width, int height) : m_width(width), m_height(height), m_pixels(std::size_t(width) * height, BACKGROUND) {}

    void mix(int x, int y, Color color, float alpha) {
        if (x < 0 || y < 0 || x >= m_width || y >= m_height) {
            return;
        }
        Color& pixel = m_pixels[std::size_t(y) * m_width + x];
        pixel = {pixel.red + (color.red - pixel.red) * alpha, pixel.green + (color.green - pixel.green) * alpha,
                 pixel.blue + (color.blue - pixel.blue) * alpha};
    }

    void drawNumber(int left, int top, int number) {
        // 3 x 5 dots for each digit, a row in 3 bits.
        constexpr int DIGITS[10][5] = {{7, 5, 5, 5, 7}, {2, 6, 2, 2, 7}, {7, 1, 7, 4, 7}, {7, 1, 7, 1, 7}, {5, 5, 7, 1, 1},
                                       {7, 4, 7, 1, 7}, {7, 4, 7, 5, 7}, {7, 1, 1, 1, 1}, {7, 5, 7, 5, 7}, {7, 5, 7, 1, 7}};
        constexpr int DOT = 2;
        for (const char c : std::to_string(number)) {
            for (int y = 0; y < 5 * DOT; y++) {
                for (int x = 0; x < 3 * DOT; x++) {
                    if ((DIGITS[c - '0'][y / DOT] >> (2 - x / DOT) & 1) != 0) {
                        mix(left + x, top + y, {255, 255, 0}, 1);
                    }
                }
            }
            left += 4 * DOT;
        }
    }

    void save(const std::string& path) const {
        const auto put32 = [](std::string& out, std::uint32_t number) {
            for (int shift = 0; shift < 32; shift += 8) {
                out += static_cast<char>(number >> shift);
            }
        };
        std::string out = "BM";
        const std::uint32_t size = static_cast<std::uint32_t>(m_pixels.size()) * 4;
        for (const std::uint32_t number : {54 + size, 0u, 54u, 40u, std::uint32_t(m_width), std::uint32_t(-m_height), 1u | 32u << 16, 0u, size, 0u, 0u, 0u, 0u}) {
            put32(out, number);
        }
        for (const Color& color : m_pixels) {
            out += static_cast<char>(static_cast<int>(color.blue));
            out += static_cast<char>(static_cast<int>(color.green));
            out += static_cast<char>(static_cast<int>(color.red));
            out += '\xFF';
        }
        std::ofstream(path, std::ios::binary).write(out.data(), static_cast<std::streamsize>(out.size()));
    }

private:
    int m_width;
    int m_height;
    std::vector<Color> m_pixels;
};

// The pixel at u, v, as a graphics card without filter finds it.
const std::uint8_t* pixelAt(const Texture& texture, float u, float v) {
    const auto place = [&](float at, int size) {
        const int pixel = static_cast<int>(std::floor(at * static_cast<float>(size)));
        return texture.repeats ? (pixel % size + size) % size : std::clamp(pixel, 0, size - 1);
    };
    return &texture.pixels[(std::size_t(place(v, texture.height)) * texture.width + place(u, texture.width)) * 4];
}

struct ScreenPoint {
    float x = 0, y = 0, depth = 0, u = 0, v = 0;
};

// Seen from one corner and a little above, or from the opposite corner, without perspective.
class ModelDrawer {
public:
    ModelDrawer(Picture& picture, int left, int top, int size, const Assets& assets, int skin, bool from_behind = false)
        : m_turn(from_behind ? -1.0f : 1.0f), m_picture(picture), m_left(left), m_top(top), m_size(size), m_assets(assets), m_skin(skin),
          m_depths(std::size_t(size) * size, std::numeric_limits<float>::max()) {}

    void draw(const DetailLevel& level) {
        std::vector<Vec3f> points(level.indices.size());
        Vec3f low = {1e9f, 1e9f, 0};
        Vec3f high = {-1e9f, -1e9f, 0};
        for (const ModelPart& part : level.parts) {
            for (std::uint32_t i = part.first_index; i < part.first_index + part.index_count; i++) {
                points[i] = view(placeAtRest(level, part.bone, level.vertices[level.indices[i]].position));
                low = {std::min(low.x, points[i].x), std::min(low.y, points[i].y), 0};
                high = {std::max(high.x, points[i].x), std::max(high.y, points[i].y), 0};
            }
        }
        const float scale = static_cast<float>(m_size - 6) / std::max({high.x - low.x, high.y - low.y, 0.001f});
        for (const bool see_through : {false, true}) {
            for (const ModelPart& part : level.parts) {
                const Texture* const texture = m_assets.textures.find(part.skin == SkinPicture::NONE ? part.texture : skinTexture(m_skin, part.skin));
                if ((texture != nullptr && texture->draw_mode == DrawMode::SEE_THROUGH) != see_through) {
                    continue;
                }
                for (std::uint32_t i = part.first_index; i < part.first_index + part.index_count; i += 3) {
                    ScreenPoint corners[3];
                    for (int j = 0; j < 3; j++) {
                        const Vertex& vertex = level.vertices[level.indices[i + j]];
                        const Vec3f& point = points[i + j];
                        corners[j] = {(point.x - (low.x + high.x) / 2) * scale + static_cast<float>(m_size) / 2,
                                      (point.y - (low.y + high.y) / 2) * scale + static_cast<float>(m_size) / 2, point.z, vertex.u, vertex.v};
                    }
                    drawTriangle(corners, texture);
                }
            }
        }
    }

private:
    // x to the right, y down, z away from the eye.
    Vec3f view(const Vec3f& p) const {
        const float turned_x = (p.x * 0.78f - p.y * 0.62f) * m_turn;
        const float turned_y = (p.x * 0.62f + p.y * 0.78f) * m_turn;
        return {-turned_x, -(p.z * 0.94f - turned_y * 0.34f), -(turned_y * 0.94f + p.z * 0.34f)};
    }

    void drawTriangle(const ScreenPoint (&c)[3], const Texture* texture) {
        // Counterclockwise is the front; y goes down here, so its area is negative.
        const float area = (c[1].x - c[0].x) * (c[2].y - c[0].y) - (c[1].y - c[0].y) * (c[2].x - c[0].x);
        if (area >= 0) {
            return;
        }
        for (int y = std::max(0, static_cast<int>(std::min({c[0].y, c[1].y, c[2].y}))); y < m_size && static_cast<float>(y) <= std::max({c[0].y, c[1].y, c[2].y}); y++) {
            for (int x = std::max(0, static_cast<int>(std::min({c[0].x, c[1].x, c[2].x}))); x < m_size && static_cast<float>(x) <= std::max({c[0].x, c[1].x, c[2].x}); x++) {
                const float px = static_cast<float>(x) + 0.5f;
                const float py = static_cast<float>(y) + 0.5f;
                const float b = ((px - c[0].x) * (c[2].y - c[0].y) - (py - c[0].y) * (c[2].x - c[0].x)) / area;
                const float d = ((c[1].x - c[0].x) * (py - c[0].y) - (c[1].y - c[0].y) * (px - c[0].x)) / area;
                const float a = 1 - b - d;
                float& nearest = m_depths[std::size_t(y) * m_size + x];
                const float depth = a * c[0].depth + b * c[1].depth + d * c[2].depth;
                if (a < 0 || b < 0 || d < 0 || depth > nearest) {
                    continue;
                }
                Color color = {200, 200, 200};
                float alpha = 1;
                if (texture != nullptr) {
                    const std::uint8_t* const pixel = pixelAt(*texture, a * c[0].u + b * c[1].u + d * c[2].u, a * c[0].v + b * c[1].v + d * c[2].v);
                    color = {float(pixel[0]), float(pixel[1]), float(pixel[2])};
                    alpha = static_cast<float>(pixel[3]) / 255;
                }
                if (alpha == 0) {
                    continue;
                }
                m_picture.mix(m_left + x, m_top + y, color, alpha);
                if (texture == nullptr || texture->draw_mode != DrawMode::SEE_THROUGH) {
                    nearest = depth;
                }
            }
        }
    }

    float m_turn;
    Picture& m_picture;
    int m_left;
    int m_top;
    int m_size;
    const Assets& m_assets;
    int m_skin;
    std::vector<float> m_depths;
};

// Draws the ground and what stands on it with perspective, as from a bike, or from above like a map.
class WorldDrawer {
public:
    // Looks along `heading` (radians, counterclockwise from the x axis).
    WorldDrawer(Picture& picture, int left, int top, int width, int height, const Assets& assets, Vec3f eye, float heading)
        : m_picture(picture), m_left(left), m_top(top), m_width(width), m_height(height), m_assets(assets), m_eye(eye),
          m_forward_x(std::cos(heading)), m_forward_y(std::sin(heading)), m_scale(static_cast<float>(height) / 2 / std::tan(0.349f)) {
        clear();
    }
    // From above: one pixel is `metres` wide.
    WorldDrawer(Picture& picture, int size, const Assets& assets, float metres)
        : m_picture(picture), m_left(0), m_top(0), m_width(size), m_height(size), m_assets(assets), m_scale(1 / metres), m_is_map(true) {
        clear();
    }

    void drawAll() {
        const std::vector<WorldCell>& cells = m_assets.world.cells;
        for (const bool see_through : {false, true}) {
            for (const WorldCell& cell : cells) {
                const float reach = FAR_LIMIT + 200;
                if (!cell.exists || (!m_is_map && (std::abs(cell.middle.x - m_eye.x) > reach || std::abs(cell.middle.y - m_eye.y) > reach))) {
                    continue;
                }
                for (const GroundPart& part : cell.mesh.parts) {
                    drawPart(cell.mesh.vertices, &cell.mesh.colors, cell.mesh.indices, part.first_index, part.index_count, m_assets.textures.find(part.texture),
                             see_through, [&](const Vec3f& p) { return Vec3f{p.x + cell.middle.x, p.y + cell.middle.y, p.z}; });
                }
                if (m_is_map) {
                    continue;
                }
                for (const SceneryItem& item : cell.scenery) {
                    if (item.is_here) {
                        drawItem(item, see_through);
                    }
                }
            }
        }
    }

    void dot(const Vec3f& place, int radius, Color color) {
        const ScreenPoint point = project({place, 0, 0, {}});
        for (int y = -radius; y <= radius; y++) {
            for (int x = -radius; x <= radius; x++) {
                m_picture.mix(m_left + static_cast<int>(point.x) + x, m_top + static_cast<int>(point.y) + y, color, 1);
            }
        }
    }

private:
    static constexpr float NEAR_LIMIT = 1;
    static constexpr float FAR_LIMIT = 700;

    struct Corner {
        Vec3f place;  // from the camera: right, up, forward; on the map as in the world
        float u = 0, v = 0;
        Color light = {1, 1, 1};
    };

    void clear() {
        m_depths.assign(std::size_t(m_width) * m_height, 0);
        for (int y = 0; y < m_height; y++) {
            for (int x = 0; x < m_width; x++) {
                m_picture.mix(m_left + x, m_top + y, FOG, 1);
            }
        }
    }

    Vec3f view(const Vec3f& p) const {
        if (m_is_map) {
            return p;
        }
        const Vec3f d = {p.x - m_eye.x, p.y - m_eye.y, p.z - m_eye.z};
        return {d.x * m_forward_y - d.y * m_forward_x, d.z, d.x * m_forward_x + d.y * m_forward_y};
    }

    // depth is larger for what is nearer.
    ScreenPoint project(const Corner& corner) const {
        const float half_width = static_cast<float>(m_width) / 2;
        const float half_height = static_cast<float>(m_height) / 2;
        if (m_is_map) {
            return {half_width + corner.place.x * m_scale, half_height - corner.place.y * m_scale, corner.place.z + 10'000, corner.u, corner.v};
        }
        const float w = 1 / corner.place.z;
        return {half_width + corner.place.x * w * m_scale, half_height - corner.place.y * w * m_scale, w, corner.u * w, corner.v * w};
    }

    void drawItem(const SceneryItem& item, bool see_through) {
        const Model* const model = m_assets.models.find(item.model);
        const float dx = m_eye.x - item.position.x;
        const float dy = m_eye.y - item.position.y;
        if (model == nullptr || dx * dx + dy * dy > FAR_LIMIT * FAR_LIMIT) {
            return;
        }
        DetailLevel turn;  // only to turn points the way models do
        const float angle = std::atan2(dy, dx) / 2;
        turn.bones.push_back({Bone::NONE, item.position, item.faces_camera ? Quat{0, 0, std::sin(angle), std::cos(angle)} : item.rotation, false});
        const DetailLevel& level = model->levels.front();
        for (const ModelPart& part : level.parts) {
            drawPart(level.vertices, nullptr, level.indices, part.first_index, part.index_count, m_assets.textures.find(part.texture), see_through,
                     [&](const Vec3f& p) { return placeAtRest(turn, 0, placeAtRest(level, part.bone, p)); });
        }
    }

    template <typename Place>
    void drawPart(const std::vector<Vertex>& vertices, const std::vector<std::uint8_t>* colors, const std::vector<std::uint32_t>& indices,
                  std::uint32_t first, std::uint32_t count, const Texture* texture, bool see_through, Place place) {
        if ((texture != nullptr && texture->draw_mode == DrawMode::SEE_THROUGH) != see_through) {
            return;
        }
        for (std::uint32_t i = first; i < first + count; i += 3) {
            std::vector<Corner> corners;
            for (int j = 0; j < 3; j++) {
                const std::uint32_t index = indices[i + j];
                Corner corner = {view(place(vertices[index].position)), vertices[index].u, vertices[index].v, {1, 1, 1}};
                if (colors != nullptr) {
                    const std::uint8_t* const color = &(*colors)[std::size_t(index) * 4];
                    corner.light = {float(color[0]) / 255, float(color[1]) / 255, float(color[2]) / 255};
                }
                corners.push_back(corner);
            }
            if (!m_is_map) {
                cutAtNearLimit(corners);
            }
            for (std::size_t j = 2; j < corners.size(); j++) {
                drawTriangle(corners[0], corners[j - 1], corners[j], texture);
            }
        }
    }

    static void cutAtNearLimit(std::vector<Corner>& corners) {
        std::vector<Corner> kept;
        for (std::size_t i = 0; i < corners.size(); i++) {
            const Corner& a = corners[i];
            const Corner& b = corners[(i + 1) % corners.size()];
            if (a.place.z >= NEAR_LIMIT) {
                kept.push_back(a);
            }
            if ((a.place.z >= NEAR_LIMIT) != (b.place.z >= NEAR_LIMIT)) {
                const float t = (NEAR_LIMIT - a.place.z) / (b.place.z - a.place.z);
                const auto mix = [t](float from, float to) { return from + (to - from) * t; };
                kept.push_back({{mix(a.place.x, b.place.x), mix(a.place.y, b.place.y), NEAR_LIMIT}, mix(a.u, b.u), mix(a.v, b.v),
                                {mix(a.light.red, b.light.red), mix(a.light.green, b.light.green), mix(a.light.blue, b.light.blue)}});
            }
        }
        corners = kept;
    }

    void drawTriangle(const Corner& first, const Corner& second, const Corner& third, const Texture* texture) {
        const ScreenPoint c[3] = {project(first), project(second), project(third)};
        // As in ModelDrawer: only the front.
        const float area = (c[1].x - c[0].x) * (c[2].y - c[0].y) - (c[1].y - c[0].y) * (c[2].x - c[0].x);
        if (area >= 0) {
            return;
        }
        const auto limit = [](float value, int size) { return static_cast<int>(std::clamp(value, 0.0f, static_cast<float>(size))); };
        const int right = limit(std::max({c[0].x, c[1].x, c[2].x}) + 1, m_width);
        const int bottom = limit(std::max({c[0].y, c[1].y, c[2].y}) + 1, m_height);
        for (int y = limit(std::min({c[0].y, c[1].y, c[2].y}), m_height); y < bottom; y++) {
            for (int x = limit(std::min({c[0].x, c[1].x, c[2].x}), m_width); x < right; x++) {
                const float px = static_cast<float>(x) + 0.5f;
                const float py = static_cast<float>(y) + 0.5f;
                const float b = ((px - c[0].x) * (c[2].y - c[0].y) - (py - c[0].y) * (c[2].x - c[0].x)) / area;
                const float d = ((c[1].x - c[0].x) * (py - c[0].y) - (c[1].y - c[0].y) * (px - c[0].x)) / area;
                const float a = 1 - b - d;
                float& nearest = m_depths[std::size_t(y) * m_width + x];
                const float depth = a * c[0].depth + b * c[1].depth + d * c[2].depth;
                if (a < 0 || b < 0 || d < 0 || depth < nearest) {
                    continue;
                }
                const float w = m_is_map ? 1 : depth;
                const auto mix = [&](float p, float q, float r) {
                    return m_is_map ? a * p + b * q + d * r : (a * p * c[0].depth + b * q * c[1].depth + d * r * c[2].depth) / w;
                };
                Color color = {255 * mix(first.light.red, second.light.red, third.light.red), 255 * mix(first.light.green, second.light.green, third.light.green),
                               255 * mix(first.light.blue, second.light.blue, third.light.blue)};
                float alpha = 1;
                if (texture != nullptr) {
                    const std::uint8_t* const pixel =
                        pixelAt(*texture, (a * c[0].u + b * c[1].u + d * c[2].u) / w, (a * c[0].v + b * c[1].v + d * c[2].v) / w);
                    color = {color.red * pixel[0] / 255, color.green * pixel[1] / 255, color.blue * pixel[2] / 255};
                    alpha = static_cast<float>(pixel[3]) / 255;
                }
                if (alpha == 0) {
                    continue;
                }
                if (!m_is_map) {
                    const float depth_value = FAR_LIMIT / (FAR_LIMIT - NEAR_LIMIT) * (1 - NEAR_LIMIT * depth);
                    const float fog = std::clamp((depth_value - 0.996f) / 0.004f, 0.0f, 1.0f);
                    color = {color.red + (FOG.red - color.red) * fog, color.green + (FOG.green - color.green) * fog, color.blue + (FOG.blue - color.blue) * fog};
                }
                m_picture.mix(m_left + x, m_top + y, color, alpha);
                if (texture == nullptr || texture->draw_mode != DrawMode::SEE_THROUGH) {
                    nearest = depth;
                }
            }
        }
    }

    static constexpr Color FOG = {123, 140, 206};

    Picture& m_picture;
    int m_left, m_top, m_width, m_height;
    const Assets& m_assets;
    Vec3f m_eye;
    float m_forward_x = 1, m_forward_y = 0;
    float m_scale;
    bool m_is_map = false;
    std::vector<float> m_depths;
};

const WorldCell* cellAt(const World& world, float x, float y) {
    const float size = static_cast<float>(world.cell_size) / GROUND_UNITS_PER_METRE;
    const auto column = [&](float at) { return static_cast<int>(std::floor(at / size + static_cast<float>(world.width) / 2)); };
    if (column(x) < 0 || column(y) < 0 || column(x) >= world.width || column(y) >= world.width || !world.cell(column(x), column(y)).exists) {
        return nullptr;
    }
    return &world.cell(column(x), column(y));
}

// The highest ground there of what the physics has.
float groundHeight(const World& world, float x, float y) {
    float highest = 0;
    const WorldCell* const cell = cellAt(world, x, y);
    if (cell == nullptr) {
        return highest;
    }
    const float square_size = static_cast<float>(world.cell_size) / GROUND_UNITS_PER_METRE / WorldCell::SQUARES;
    const auto square_at = [&](float from_middle) { return std::clamp(static_cast<int>(from_middle / square_size + 4), 0, WorldCell::SQUARES - 1); };
    const ListPart& groups = cell->square(square_at(x - cell->middle.x), square_at(y - cell->middle.y)).ground;
    x = (x - cell->middle.x) * GROUND_UNITS_PER_METRE;
    y = (y - cell->middle.y) * GROUND_UNITS_PER_METRE;
    for (std::uint32_t i = groups.first; i < groups.first + groups.count; i++) {
        const GroundGroup& group = cell->ground_groups[i];
        for (std::uint32_t j = group.first_triangle; j < group.first_triangle + group.triangle_count; j++) {
            const GroundCorner& a = cell->ground_corners[cell->ground_triangles[j][0]];
            const GroundCorner& b = cell->ground_corners[cell->ground_triangles[j][1]];
            const GroundCorner& c = cell->ground_corners[cell->ground_triangles[j][2]];
            const float area = float(b.x - a.x) * float(c.y - a.y) - float(b.y - a.y) * float(c.x - a.x);
            const float to_b = ((x - a.x) * float(c.y - a.y) - (y - a.y) * float(c.x - a.x)) / area;
            const float to_c = (float(b.x - a.x) * (y - a.y) - float(b.y - a.y) * (x - a.x)) / area;
            if (area < 0 && to_b >= 0 && to_c >= 0 && to_b + to_c <= 1) {
                const float height = float(a.z) + to_b * float(b.z - a.z) + to_c * float(c.z - a.z);
                highest = std::max(highest, height / (2 * GROUND_UNITS_PER_METRE));
            }
        }
    }
    return highest;
}

// The world from above, with everything beside the roads, the roads themselves and the starts of the tracks.
void drawMap(const Assets& assets, const std::string& path) {
    constexpr int PIXELS_PER_CELL = 28;
    const World& world = assets.world;
    const int size = world.width * PIXELS_PER_CELL;
    Picture picture(size, size);
    WorldDrawer drawer(picture, size, assets, static_cast<float>(world.cell_size) / GROUND_UNITS_PER_METRE / PIXELS_PER_CELL);
    drawer.drawAll();
    picture.save(path + "_ground.bmp");
    constexpr Color GROUP_COLORS[] = {{255, 255, 255}, {0, 90, 0}, {255, 230, 0}, {255, 0, 0}, {255, 0, 255}, {0, 255, 255}};
    for (const RoadNode& node : world.roads.nodes) {
        if (node.type != RoadNodeType::JUNCTION && node.type != RoadNodeType::CONTROL_POINT) {
            drawer.dot({node.x, node.y, 0}, 0, {0, 0, 0});
        }
    }
    for (const WorldCell& cell : world.cells) {
        for (const SceneryItem& item : cell.scenery) {
            if (item.is_here) {
                drawer.dot(item.position, 1, GROUP_COLORS[static_cast<int>(world.object_kinds[item.kind].group)]);
            }
        }
    }
    for (const auto& [id, track] : assets.tracks) {
        drawer.dot({track.start.x, track.start.y, 0}, 4, {0, 0, 255});
    }
    picture.save(path + "_things.bmp");
}

// What a rider sees at the start of each track, and in the middle of some roads.
void drawViews(const Assets& assets, const std::string& start) {
    constexpr int WIDTH = 480;
    constexpr int HEIGHT = 340;
    const World& world = assets.world;
    std::vector<TrackPlace> places;
    for (const auto& [id, track] : assets.tracks) {
        places.push_back(track.start);
    }
    for (std::size_t i = 0; i + 1 < world.roads.ends.size(); i += 2) {
        const int middle = (world.roads.ends[i] + world.roads.ends[i + 1]) / 2;
        const RoadNode& a = world.roads.nodes[middle];
        const RoadNode& b = world.roads.nodes[middle + 1];
        places.push_back({a.x, a.y, std::atan2(b.y - a.y, b.x - a.x)});
    }
    constexpr int COLUMNS = 4;
    constexpr int PER_SHEET = COLUMNS * 4;
    for (std::size_t sheet = 0; sheet * PER_SHEET < places.size(); sheet++) {
        Picture picture(COLUMNS * WIDTH, PER_SHEET / COLUMNS * HEIGHT);
        for (std::size_t i = sheet * PER_SHEET; i < std::min(places.size(), (sheet + 1) * PER_SHEET); i++) {
            const int left = static_cast<int>(i % PER_SHEET) % COLUMNS * WIDTH;
            const int top = static_cast<int>(i % PER_SHEET) / COLUMNS * HEIGHT;
            const TrackPlace& place = places[i];
            WorldDrawer(picture, left, top, WIDTH - 2, HEIGHT - 2, assets, {place.x, place.y, groundHeight(world, place.x, place.y) + 2.5f}, place.heading).drawAll();
            picture.drawNumber(left + 2, top + 2, static_cast<int>(i));
        }
        picture.save(std::format("{}_{:02}.bmp", start, sheet));
    }
}

// Each font's letters as a text drawn with the glyphs' places and widths.
void drawText(const Assets& assets, const std::string& path) {
    Picture picture(900, 330);
    int top = 10;
    for (const auto& [id, font] : assets.fonts) {
        for (const std::string_view text : {"ABCDEFGHIJKLMNOPQRSTUVWXYZ 0123456789", "Milk Run: 1st $1,250 +10 -3.5 (Lap 2) [OK]?!", "\"#%&'*/;<>@\\^_`{|}~="}) {
            int pen = 10;
            for (const char character : text) {
                const Glyph* const glyph = font.find(static_cast<char32_t>(character));
                const Texture* const texture = glyph == nullptr ? nullptr : assets.textures.find(glyph->texture);
                for (int y = 0; texture != nullptr && y < glyph->height; y++) {
                    for (int x = 0; x < glyph->width; x++) {
                        const std::uint8_t* const pixel = &texture->pixels[(std::size_t(glyph->top + y) * texture->width + glyph->left + x) * 4];
                        picture.mix(pen + glyph->x_offset + x, top + glyph->y_offset + y, {255, 255, 255}, static_cast<float>(pixel[3]) / 255);
                    }
                }
                pen += glyph == nullptr ? 0 : glyph->advance;
            }
            top += font.height + 8;
        }
        top += 14;
    }
    picture.save(path);
}

// Draws `count` things in rows of equal cells, spread over as many pictures as needed.
template <typename Draw>
void drawSheets(const std::string& start, std::size_t count, int cell, int columns, int rows, Draw draw) {
    const std::size_t per_sheet = std::size_t(columns) * rows;
    for (std::size_t sheet = 0; sheet * per_sheet < count; sheet++) {
        Picture picture(columns * cell, rows * cell);
        for (std::size_t i = 0; i < per_sheet && sheet * per_sheet + i < count; i++) {
            draw(picture, static_cast<int>(i) % columns * cell, static_cast<int>(i) / columns * cell, sheet * per_sheet + i);
        }
        picture.save(std::format("{}_{:02}.bmp", start, sheet));
    }
}

void drawFlat(Picture& picture, int left, int top, int cell, const Texture& texture) {
    const float scale = std::min(static_cast<float>(cell - 2) / static_cast<float>(std::max(texture.width, texture.height)), 3.0f);
    for (int y = 0; y < static_cast<int>(static_cast<float>(texture.height) * scale); y++) {
        for (int x = 0; x < static_cast<int>(static_cast<float>(texture.width) * scale); x++) {
            const auto row = static_cast<std::size_t>(static_cast<float>(y) / scale);
            const auto column = static_cast<std::size_t>(static_cast<float>(x) / scale);
            const std::uint8_t* const pixel = &texture.pixels[(row * texture.width + column) * 4];
            picture.mix(left + x, top + y, {float(pixel[0]), float(pixel[1]), float(pixel[2])}, static_cast<float>(pixel[3]) / 255);
        }
    }
}

std::vector<AssetName> namesOf(AssetKind kind) {
    std::vector<AssetName> names;
    std::copy_if(assetNames().begin(), assetNames().end(), std::back_inserter(names), [kind](const AssetName& asset) { return asset.kind == kind; });
    return names;
}

// {} writes a float with as many digits as it takes to read exactly the same one again.
void writeWorldValues(const Assets& assets, std::ofstream& file) {
    const auto place = [](const Vec3f& p) { return std::format("{} {} {}", p.x, p.y, p.z); };
    const World& world = assets.world;
    for (std::size_t i = 0; i < world.cells.size(); i++) {
        const WorldCell& cell = world.cells[i];
        if (!cell.exists) {
            continue;
        }
        for (const GroundPart& part : cell.mesh.parts) {
            for (std::uint32_t j = part.first_index; j < part.first_index + part.index_count; j++) {
                const std::uint32_t index = cell.mesh.indices[j];
                const Vertex& vertex = cell.mesh.vertices[index];
                const Vec3f& p = vertex.position;
                file << std::format("ground {} {} {} {} {} {} {} {} {} {}\n", i, part.texture.empty() ? "-" : part.texture.text(), static_cast<int>(part.surface),
                                    place({p.x + cell.middle.x, p.y + cell.middle.y, p.z}), vertex.u, vertex.v, cell.mesh.colors[index * std::size_t(4)],
                                    cell.mesh.colors[index * std::size_t(4) + 1], cell.mesh.colors[index * std::size_t(4) + 2], cell.mesh.colors[index * std::size_t(4) + 3]);
            }
        }
        for (int square = 0; square < WorldCell::SQUARES * WorldCell::SQUARES; square++) {
            const CellSquare& lists = cell.squares[square];
            for (std::uint32_t j = lists.ground.first; j < lists.ground.first + lists.ground.count; j++) {
                const GroundGroup& group = cell.ground_groups[j];
                for (std::uint32_t k = group.first_triangle; k < group.first_triangle + group.triangle_count; k++) {
                    file << std::format("triangle {} {} {}", i, square, static_cast<int>(group.surface));
                    for (const std::uint32_t corner : cell.ground_triangles[k]) {
                        const GroundCorner& c = cell.ground_corners[corner];
                        file << std::format(" {} {} {} {} {} {}", c.x, c.y, c.z, c.color[0], c.color[1], c.color[2]);
                    }
                    file << '\n';
                }
            }
            for (std::uint32_t j = lists.walls.first; j < lists.walls.first + lists.walls.count; j++) {
                const Wall& wall = cell.walls[cell.wall_numbers[j]];
                file << std::format("wall {} {} {} {} {} {} {} {}\n", i, square, static_cast<int>(wall.kind), place(wall.a), place(wall.b), place(wall.c), wall.height,
                                    wall.thickness);
            }
            for (std::uint32_t j = lists.scenery.first; j < lists.scenery.first + lists.scenery.count; j++) {
                const SceneryItem& item = cell.scenery[cell.scenery_numbers[j]];
                file << std::format("thing {} {} {} {} {} {} {} {} {} {} {} {}\n", i, square, item.model.text(), static_cast<int>(item.is_here),
                                    static_cast<int>(item.faces_camera), place(item.position), item.rotation.x, item.rotation.y, item.rotation.z, item.rotation.w,
                                    item.radius, item.height);
            }
        }
    }
    for (const ObjectKind& kind : world.object_kinds) {
        file << std::format("kind {} {} {} {} {}\n", kind.model.text(), static_cast<int>(kind.is_box), kind.width_cm, kind.depth_cm, kind.height_cm);
    }
    for (const RoadNode& node : world.roads.nodes) {
        file << std::format("node {}", static_cast<int>(node.type));
        if (node.type == RoadNodeType::JUNCTION) {
            for (const int road : node.next_roads) {
                file << ' ' << road;
            }
        } else {
            file << std::format(" {} {} {} {} {} {} {} {}", node.lanes, node.flags, node.left_width, node.right_width, node.left_shoulder, node.right_shoulder, node.x, node.y);
        }
        file << '\n';
    }
    file << "ends";
    for (const int end : world.roads.ends) {
        file << ' ' << end;
    }
    file << '\n';
    for (const PickupPlace& pickup : world.pickup_places) {
        file << std::format("pickup {} {}\n", static_cast<int>(pickup.kind), place(pickup.position));
    }
    for (const auto& [id, track] : assets.tracks) {
        file << std::format("track {} {} {} {} {} {} {}", id.text(), track.start.x, track.start.y, track.start.heading, track.finish.x, track.finish.y, track.finish.heading);
        for (const int road : track.road_ends) {
            file << ' ' << road;
        }
        file << '\n';
    }
}

// Everything as text, for compare_assets.py: a line for each texture with a checksum of its pixels, and
// one for each corner of each triangle.
void writeValues(const Assets& assets, const std::string& path) {
    std::ofstream file(path);
    for (const auto* list : {&assets.textures, &assets.sprites}) {
        for (const auto& [id, texture] : *list) {
            std::uint32_t low = 1;  // Adler-32
            std::uint32_t high = 0;
            for (const std::uint8_t byte : texture.pixels) {
                low = (low + byte) % 65521;
                high = (high + low) % 65521;
            }
            file << std::format("texture {} {} {} {} {} {}\n", id.text(), texture.width, texture.height, texture.frame_count,
                                static_cast<int>(texture.draw_mode), high << 16 | low);
        }
    }
    for (const auto& [id, model] : assets.models) {
        for (std::size_t i = 0; i < model.levels.size(); i++) {
            const DetailLevel& level = model.levels[i];
            for (const ModelPart& part : level.parts) {
                for (std::uint32_t j = part.first_index; j < part.first_index + part.index_count; j++) {
                    const Vertex& vertex = level.vertices[level.indices[j]];
                    const Vec3f point = placeAtRest(level, part.bone, vertex.position);
                    file << std::format("corner {} {} {} {:.5f} {:.5f} {:.5f} {:.6f} {:.6f}\n", id.text(), i,
                                        part.texture.empty() ? "-" : part.texture.text(), point.x, point.y, point.z, vertex.u, vertex.v);
                }
            }
        }
    }
    writeWorldValues(assets, file);
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 3) {
        std::printf("asset_sheets ROM FOLDER\n");
        return 1;
    }
    addLogListener([](const LogRecord& record) { std::printf("%.*s\n", static_cast<int>(record.message.size()), record.message.data()); });
    const std::optional<Assets> assets = loadAssets(readWholeFile(argv[1]));
    if (!assets) {
        std::printf("not the ROM of Road Rash 64 (USA)\n");
        return 1;
    }
    const std::string folder = std::string(argv[2]) + "/";

    const std::vector<AssetName> models = namesOf(AssetKind::MODEL);
    for (const bool from_behind : {false, true}) {
        drawSheets(folder + (from_behind ? "models_behind" : "models"), models.size(), 200, 7, 5, [&](Picture& picture, int left, int top, std::size_t i) {
            if (const Model* const model = assets->models.find(baseId(AssetKind::MODEL, models[i].number))) {
                ModelDrawer(picture, left, top, 200, *assets, models[i].number == MODEL_PEDESTRIAN ? 48 : 0, from_behind).draw(model->levels.front());
            }
            picture.drawNumber(left + 2, top + 2, models[i].number);
        });
    }
    // Every level of the models that have several, one row for each.
    std::vector<AssetName> with_levels;
    std::copy_if(models.begin(), models.end(), std::back_inserter(with_levels), [&](const AssetName& asset) {
        const Model* const model = assets->models.find(baseId(AssetKind::MODEL, asset.number));
        return model != nullptr && model->levels.size() > 1;
    });
    drawSheets(folder + "levels", with_levels.size() * 3, 200, 6, 5, [&](Picture& picture, int left, int top, std::size_t i) {
        const int number = with_levels[i / 3].number;
        const std::vector<DetailLevel>& levels = assets->models.find(baseId(AssetKind::MODEL, number))->levels;
        if (i % 3 < levels.size()) {
            ModelDrawer(picture, left, top, 200, *assets, 20).draw(levels[i % 3]);
        }
        picture.drawNumber(left + 2, top + 2, number);
    });
    drawSheets(folder + "skins", SKIN_COUNT, 200, 7, 5, [&](Picture& picture, int left, int top, std::size_t i) {
        const Model* const body = assets->models.find(baseId(i < 47 ? MODEL_RIDER_SPORT_MAN : MODEL_PEDESTRIAN));
        if (body != nullptr) {
            ModelDrawer(picture, left, top, 200, *assets, static_cast<int>(i)).draw(body->levels.front());
        }
        picture.drawNumber(left + 2, top + 2, static_cast<int>(i));
    });
    for (const auto& [kind, name, list] : {std::tuple(AssetKind::TEXTURE, "textures", &assets->textures), std::tuple(AssetKind::SPRITE, "sprites", &assets->sprites)}) {
        const std::vector<AssetName> names = namesOf(kind);
        drawSheets(folder + name, names.size(), 100, 14, 10, [&](Picture& picture, int left, int top, std::size_t i) {
            if (const Texture* const texture = list->find(baseId(kind, names[i].number))) {
                drawFlat(picture, left, top, 100, *texture);
            }
            picture.drawNumber(left + 2, top + 86, names[i].number);
        });
    }
    drawText(*assets, folder + "letters.bmp");
    drawMap(*assets, folder + "map");
    drawViews(*assets, folder + "views");
    writeValues(*assets, folder + "values.txt");
    std::printf("%zu models, %zu textures, %zu sprites, %d left out\n", assets->models.size(), assets->textures.size(), assets->sprites.size(), assets->left_out);
    return 0;
}
