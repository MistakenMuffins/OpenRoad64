#include "blinkers.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <optional>

namespace {

constexpr int MOST_FRAMES = 32;

// A lamp in a picture: pixels next to each other that go on and off together.
struct Spot {
    float u = 0, v = 0;  // its middle
    float part = 0;      // of the picture
    LightColor color;    // while it shines
    std::uint32_t on_frames = 0;
};

// In which frames a pixel is bright; 0 if it doesn't change much.
std::uint32_t framesOf(const Texture& texture, std::size_t pixel) {
    constexpr int LEAST_CHANGE = 90;
    std::uint8_t values[MOST_FRAMES];
    for (int i = 0; i < texture.frame_count; i++) {
        const std::uint8_t* const color = texture.pixels.data() + texture.frameBytes() * static_cast<std::size_t>(i) + 4 * pixel;
        values[i] = std::max({color[0], color[1], color[2]});
    }
    const auto [least, most] = std::minmax_element(values, values + texture.frame_count);
    std::uint32_t frames = 0;
    for (int i = 0; i < texture.frame_count && *most - *least >= LEAST_CHANGE; i++) {
        frames |= values[i] > (*least + *most) / 2 ? 1u << i : 0;
    }
    return frames;
}

std::vector<Spot> spotsOf(const Texture& texture) {
    constexpr float LEAST_PART = 0.01f;
    constexpr int LEAST_WIDTH = 3;  // pixels: less is the rim of something
    if (texture.frame_count < 2 || texture.frame_count > MOST_FRAMES) {
        return {};
    }
    const int width = texture.width, height = texture.height;
    std::vector<std::uint32_t> frames(static_cast<std::size_t>(width * height));
    for (std::size_t i = 0; i < frames.size(); i++) {
        frames[i] = framesOf(texture, i);
    }
    std::vector<Spot> spots;
    for (std::size_t start = 0; start < frames.size(); start++) {
        const std::uint32_t on = frames[start];
        if (on == 0) {
            continue;
        }
        const std::uint8_t* const lit = texture.pixels.data() + texture.frameBytes() * static_cast<std::size_t>(std::countr_zero(on));
        std::vector<std::size_t> pixels = {start};
        frames[start] = 0;  // looked at
        std::int64_t x_sum = 0, y_sum = 0, colors[3] = {};
        for (std::size_t i = 0; i < pixels.size(); i++) {
            const int x = static_cast<int>(pixels[i]) % width, y = static_cast<int>(pixels[i]) / width;
            x_sum += x;
            y_sum += y;
            for (std::size_t c = 0; c < 3; c++) {
                colors[c] += lit[4 * pixels[i] + c];
            }
            for (const auto& [to_x, to_y] : {std::pair{x - 1, y}, {x + 1, y}, {x, y - 1}, {x, y + 1}}) {
                if (const auto next = static_cast<std::size_t>(to_y * width + to_x); to_x >= 0 && to_x < width && to_y >= 0 && to_y < height && frames[next] == on) {
                    frames[next] = 0;
                    pixels.push_back(next);
                }
            }
        }
        const auto count = static_cast<std::int64_t>(pixels.size());
        const int middle_x = static_cast<int>(x_sum / count), middle_y = static_cast<int>(y_sum / count);
        // A rim has nothing in its middle.
        const auto is_part = [&](int x, int y) { return std::ranges::find(pixels, static_cast<std::size_t>(y * width + x)) != pixels.end(); };
        const bool is_whole = middle_x >= LEAST_WIDTH / 2 && middle_x + LEAST_WIDTH / 2 < width && middle_y >= LEAST_WIDTH / 2 && middle_y + LEAST_WIDTH / 2 < height &&
                              is_part(middle_x, middle_y) && is_part(middle_x - 1, middle_y) && is_part(middle_x + 1, middle_y) && is_part(middle_x, middle_y - 1) && is_part(middle_x, middle_y + 1);
        const float part = static_cast<float>(count) / static_cast<float>(width * height);
        if (part < LEAST_PART || !is_whole) {
            continue;
        }
        // As strong as it gets: the picture's own is mixed with its glass and its frame.
        const std::int64_t strongest = std::max({colors[0], colors[1], colors[2], std::int64_t(1)});
        const auto part_of = [&](std::size_t c) { return static_cast<float>(colors[c]) / static_cast<float>(strongest); };
        // And a little white, the more the darker it is: one hardly sees a deep blue at night.
        const float white = std::max(0.4f - (0.3f * part_of(0) + 0.59f * part_of(1) + 0.11f * part_of(2)), 0.0f);
        const auto full = [&](std::size_t c) { return static_cast<std::uint8_t>(std::lround(std::lerp(part_of(c), 1.0f, white) * 255)); };
        spots.push_back({(static_cast<float>(x_sum) / static_cast<float>(count) + 0.5f) / static_cast<float>(width), (static_cast<float>(y_sum) / static_cast<float>(count) + 0.5f) / static_cast<float>(height),
                         part, {full(0), full(1), full(2)}, on});
    }
    return spots;
}

struct Found {
    Blinker blinker;
    float area = 0;  // square metres
};

// Where the spot is on a triangle, if it is there. The picture may be repeated or mirrored.
std::optional<Found> onTriangle(const Spot& spot, const std::array<const Vertex*, 3>& corners, const std::array<Vec3f, 3>& places) {
    constexpr float MOST_TIMES = 8;  // that the picture is there on one triangle
    const float au = corners[1]->u - corners[0]->u, av = corners[1]->v - corners[0]->v, bu = corners[2]->u - corners[0]->u, bv = corners[2]->v - corners[0]->v;
    const float turned = au * bv - bu * av;
    const Vec3f a = RR_vec3Sub(places[1], places[0]), b = RR_vec3Sub(places[2], places[0]);
    if (std::abs(turned) < 1e-6f) {
        return std::nullopt;
    }
    const auto [least_u, most_u] = std::minmax({corners[0]->u, corners[1]->u, corners[2]->u});
    const auto [least_v, most_v] = std::minmax({corners[0]->v, corners[1]->v, corners[2]->v});
    if (most_u - least_u > MOST_TIMES || most_v - least_v > MOST_TIMES) {
        return std::nullopt;
    }
    for (float u = std::floor(least_u) + spot.u; u <= most_u; u++) {
        for (float v = std::floor(least_v) + spot.v; v <= most_v; v++) {
            const float to_u = u - corners[0]->u, to_v = v - corners[0]->v;
            const float along_a = (to_u * bv - bu * to_v) / turned, along_b = (au * to_v - to_u * av) / turned;
            if (along_a >= 0 && along_b >= 0 && along_a + along_b <= 1) {
                Found found;
                found.blinker.light = {.kind = LightKind::BLINKER, .position = RR_vec3Add(places[0], RR_vec3Add(RR_vec3Scale(a, along_a), RR_vec3Scale(b, along_b))), .color = spot.color};
                found.blinker.on_frames = spot.on_frames;
                found.area = spot.part * RR_vec3Length(RR_vec3Cross(a, b)) / std::abs(turned);
                return found;
            }
        }
    }
    return std::nullopt;
}

}  // namespace

bool Blinker::isOn(double seconds) const {
    const auto time_ms = static_cast<std::uint64_t>(std::max(seconds, 0.0) * 1000);  // as the shader does it
    return (on_frames >> (time_ms / static_cast<std::uint64_t>(frame_ms) % static_cast<std::uint64_t>(frame_count)) & 1) != 0;
}

std::vector<Blinker> findBlinkers(const Model& model, const ContentList<Texture>& textures) {
    constexpr float CLOSE = 0.7f;        // metres
    constexpr float LEAST_AREA = 0.04f;  // of the largest: smaller ones aren't seen from far away
    constexpr float GLOW_BY_WIDTH = 3, SMALLEST_GLOW = 0.75f, LARGEST_GLOW_OF_ONE = 1.25f;  // times the usual one; the lamp's width in metres
    std::vector<Found> all;
    if (model.levels.empty()) {
        return {};
    }
    const DetailLevel& level = model.levels.front();
    for (const ModelPart& part : level.parts) {
        const Texture* const texture = textures.find(part.texture);
        if (texture == nullptr || texture->frame_count < 2) {
            continue;
        }
        for (const Spot& spot : spotsOf(*texture)) {
            for (std::uint32_t i = part.first_index; i + 2 < part.first_index + part.index_count; i += 3) {
                std::array<const Vertex*, 3> corners;
                std::array<Vec3f, 3> places;
                for (std::uint32_t c = 0; c < 3; c++) {
                    corners[c] = &level.vertices[level.indices[i + c]];
                    places[c] = placeAtRest(level, part.bone, corners[c]->position);
                }
                std::optional<Found> found = onTriangle(spot, corners, places);
                if (!found) {
                    continue;
                }
                found->blinker.frame_count = texture->frame_count;
                found->blinker.frame_ms = std::max(static_cast<int>(std::lround(texture->frame_seconds * 1000)), 1);
                const auto same = std::ranges::find_if(all, [&](const Found& other) {
                    return other.blinker.on_frames == found->blinker.on_frames && other.blinker.light.color == found->blinker.light.color &&
                           RR_vec3Distance(other.blinker.light.position, found->blinker.light.position) < CLOSE;
                });
                if (same == all.end()) {
                    all.push_back(*found);
                    continue;
                }
                Vec3f& place = same->blinker.light.position;
                same->area += found->area;
                place = RR_vec3Lerp(place, found->blinker.light.position, found->area / same->area);
            }
        }
    }
    const float largest = all.empty() ? 0 : std::ranges::max(all, {}, &Found::area).area;
    std::vector<Blinker> blinkers;
    for (const Found& found : all) {
        if (found.area >= largest * LEAST_AREA) {
            Blinker& blinker = blinkers.emplace_back(found.blinker);
            // The larger the lamp, the larger its glow, in steps of a quarter.
            blinker.light.glow = std::clamp(std::round(std::sqrt(found.area) * GLOW_BY_WIDTH * 4) / 4, SMALLEST_GLOW, LARGEST_GLOW_OF_ONE);
        }
    }
    return blinkers;
}
