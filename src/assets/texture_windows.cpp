#include "texture_windows.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "world_map.hpp"

namespace {

// Parts of the names of textures, in small letters. The ROM cuts long names off.
constexpr const char* BUILDINGS[] = {
    "_b_downtown", "_b_industrial", "_bb_industrial", "_b_chinatown", "_b_china_tower", "_b_airport", "_capfront", "_capwindows",
    "_hospital", "convention", "_b_indus_park", "schoolhouse_front", "schoolhouse_side", "_b_apartment", "_b_statepark_lodge",
    "_b_statepark_inn", "_b_gasstation", "_b_fastfood.", "bowling.", "building_facade", "greytower", "_firedept", "_b_parkgarage"};
constexpr const char* WITHOUT_WINDOWS[] = {"step", "suport", "stair", "tuffguyz", "football", "museum", "_wall", "floor", "sign", "_side_alt", "deck", "planter"};

// Which pixels are glass, row by row.
std::vector<bool> glassOf(const Texture& texture) {
    constexpr int AROUND = 4;  // pixels to each side
    const int width = texture.width, height = texture.height;
    const auto at = [width](int x, int y) { return static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x); };
    std::vector<float> light(at(0, height));
    for (std::size_t i = 0; i < light.size(); i++) {
        light[i] = 0.3f * texture.pixels[i * 4] + 0.59f * texture.pixels[i * 4 + 1] + 0.11f * texture.pixels[i * 4 + 2];
    }
    std::vector<float> sorted = light;
    std::ranges::nth_element(sorted, sorted.begin() + static_cast<std::ptrdiff_t>(sorted.size() / 2));
    const float middle = sorted[sorted.size() / 2];
    std::vector<bool> glass(light.size());
    for (int y = 0; y < height; y++) {
        for (int x = 0; x < width; x++) {
            float sum = 0;
            for (int j = -AROUND; j <= AROUND; j++) {
                for (int i = -AROUND; i <= AROUND; i++) {
                    sum += light[at(((x + i) % width + width) % width, ((y + j) % height + height) % height)];
                }
            }
            const float mean = sum / ((2 * AROUND + 1) * (2 * AROUND + 1));
            const std::uint8_t* const pixel = &texture.pixels[at(x, y) * 4];
            const float here = light[at(x, y)];
            const bool is_blue = pixel[2] > pixel[0] + 18 && pixel[2] >= pixel[1] - 12;
            const bool is_dark = here < 42 || (here < 0.62f * middle && here < 95) || (here < 0.8f * mean && here < 110);
            glass[at(x, y)] = is_blue || is_dark;
        }
    }
    return glass;
}

// Whether a patch of `area` pixels of glass has the shape of a window, in a picture of that size.
bool isWindow(const TextureWindow& box, int area, int width, int height) {
    const int across = box.right - box.left, down = box.bottom - box.top;
    const auto [least, most] = std::minmax(across, down);
    const float wide = static_cast<float>(across) / static_cast<float>(width), high = static_cast<float>(down) / static_cast<float>(height);
    const bool is_band = wide >= 0.4f;
    // The edge of the roof, or the pavement.
    const bool is_edge = across == width && (box.top == 0 || box.bottom == height);
    const bool is_speck = area < 6 || (least < 3 && !is_band);
    const bool is_long = static_cast<float>(most) > static_cast<float>(6 * least) + (is_band ? static_cast<float>(width) * 0.4f : 0);
    const bool fills_box = area * 2 >= across * down;
    const bool is_too_large = high > 0.4f || (wide > 0.7f && high > 0.25f) || wide * high > 0.3f;
    return !is_edge && !is_speck && !is_long && fills_box && !is_too_large;
}

// The box around each patch of glass that has the shape of a window.
std::vector<TextureWindow> panesIn(std::vector<bool> glass, int width, int height) {
    const auto at = [width](int x, int y) { return static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x); };
    std::vector<TextureWindow> panes;
    for (int y = 0; y < height; y++) {
        for (int x = 0; x < width; x++) {
            if (!glass[at(x, y)]) {
                continue;
            }
            TextureWindow box = {x, y, x + 1, y + 1};
            int area = 0;
            std::vector<std::array<int, 2>> left = {{x, y}};
            glass[at(x, y)] = false;
            while (!left.empty()) {
                const auto [i, j] = left.back();
                left.pop_back();
                area++;
                box = {std::min(box.left, i), std::min(box.top, j), std::max(box.right, i + 1), std::max(box.bottom, j + 1)};
                for (const auto& [a, b] : {std::array{i + 1, j}, {i - 1, j}, {i, j + 1}, {i, j - 1}}) {
                    if (a >= 0 && a < width && b >= 0 && b < height && glass[at(a, b)]) {
                        glass[at(a, b)] = false;
                        left.push_back({a, b});
                    }
                }
            }
            if (isWindow(box, area, width, height)) {
                panes.push_back(box);
            }
        }
    }
    return panes;
}

// A wall that is all glass: offices, floor above floor.
std::vector<TextureWindow> officesIn(int width, int height, int floors) {
    constexpr int BAYS = 4;
    const auto part = [](int size, int number, int count, float inside) { return static_cast<int>((static_cast<float>(number) + inside) * static_cast<float>(size) / static_cast<float>(count)); };
    std::vector<TextureWindow> panes;
    for (int floor = 0; floor < floors; floor++) {
        for (int bay = 0; bay < BAYS; bay++) {
            panes.push_back({part(width, bay, BAYS, 0.12f), part(height, floor, floors, 0.2f), part(width, bay, BAYS, 0.88f), part(height, floor, floors, 0.75f)});
        }
    }
    return panes;
}

}  // namespace

std::vector<TextureWindow> usualWindows(const Texture& texture) {
    constexpr float ALL_GLASS = 0.6f;
    std::string name = texture.original_name;
    std::ranges::transform(name, name.begin(), [](unsigned char letter) { return static_cast<char>(std::tolower(letter)); });
    const auto is_in_name = [&name](const char* part) { return name.find(part) != std::string::npos; };
    if (texture.width < 1 || texture.height < 1 || std::ranges::none_of(BUILDINGS, is_in_name) || std::ranges::any_of(WITHOUT_WINDOWS, is_in_name)) {
        return {};
    }
    const std::vector<bool> glass = glassOf(texture);
    const float part = static_cast<float>(std::ranges::count(glass, true)) / static_cast<float>(glass.size());
    std::vector<TextureWindow> windows = part < ALL_GLASS ? panesIn(glass, texture.width, texture.height) : officesIn(texture.width, texture.height, is_in_name("2s") ? 2 : 4);
    std::erase_if(windows, [](const TextureWindow& window) { return window.right <= window.left || window.bottom <= window.top; });
    windows.resize(std::min(windows.size(), MOST_WINDOWS));
    return windows;
}

std::vector<WallTexture> wallTextures(const WorldMap& world) {
    constexpr float STEEP = 0.5f;           // how far a wall may face up
    constexpr float LEAST = 1, MOST = 40;  // metres
    struct Use {
        float walls = 0, all = 0;     // in square metres
        float width = 0, height = 0;  // times the area of the walls
    };
    std::map<TextId, Use> uses;
    for (const WorldCell& cell : world.cells) {
        for (const GroundPart& part : cell.mesh.parts) {
            if (part.texture == TextId() || part.surface == Surface::ROAD) {
                continue;
            }
            Use& use = uses[part.texture];
            for (std::uint32_t i = part.first_index; i + 2 < part.first_index + part.index_count; i += 3) {
                const Vertex& a = cell.mesh.vertices[cell.mesh.indices[i]];
                const Vertex& b = cell.mesh.vertices[cell.mesh.indices[i + 1]];
                const Vertex& c = cell.mesh.vertices[cell.mesh.indices[i + 2]];
                const Vec3f ab = RR_vec3Sub(b.position, a.position), ac = RR_vec3Sub(c.position, a.position);
                const Vec3f normal = RR_vec3Cross(ab, ac);
                const float area = RR_vec3Length(normal) / 2;
                use.all += area;
                const float u1 = b.u - a.u, v1 = b.v - a.v, u2 = c.u - a.u, v2 = c.v - a.v;
                const float across = u1 * v2 - u2 * v1;
                if (area <= 0 || std::abs(normal.z) > STEEP * area * 2 || std::abs(across) < 1e-6f) {
                    continue;
                }
                use.walls += area;
                use.width += area * RR_vec3Length(RR_vec3Sub(RR_vec3Scale(ab, v2), RR_vec3Scale(ac, v1))) / std::abs(across);
                use.height += area * RR_vec3Length(RR_vec3Sub(RR_vec3Scale(ac, u1), RR_vec3Scale(ab, u2))) / std::abs(across);
            }
        }
    }
    std::vector<WallTexture> walls;
    for (const auto& [id, use] : uses) {
        if (use.walls > use.all / 2) {
            walls.push_back({id, std::clamp(use.width / use.walls, LEAST, MOST), std::clamp(use.height / use.walls, LEAST, MOST)});
        }
    }
    return walls;
}
