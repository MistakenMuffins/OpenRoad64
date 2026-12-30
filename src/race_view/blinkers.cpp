#include "blinkers.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>

#include "assets/blinking_pictures.hpp"

namespace {

struct Found {
    Blinker blinker;
    float area = 0;  // square metres
};

// Where the spot is on a triangle, if it is there. The picture may be repeated or mirrored.
std::optional<Found> onTriangle(const BlinkingSpot& spot, const std::array<const Vertex*, 3>& corners, const std::array<Vec3f, 3>& places) {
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
        for (const BlinkingSpot& spot : blinkingSpots(*texture)) {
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
