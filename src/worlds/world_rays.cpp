#include "world_rays.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace {

struct Ray {
    Vec3f from, direction;
};

// The part of the way in which the ray is between two planes. False if it is never.
bool cutTo(float from, float direction, float low, float high, float& enters, float& leaves) {
    if (direction == 0) {
        return from >= low && from <= high;
    }
    float first = (low - from) / direction, second = (high - from) / direction;
    if (first > second) {
        std::swap(first, second);
    }
    enters = std::max(enters, first);
    leaves = std::min(leaves, second);
    return enters <= leaves;
}

bool meetsBox(const Ray& ray, const Vec3f& lowest, const Vec3f& highest, float farthest) {
    constexpr float MARGIN = 0.1f;
    float enters = 0, leaves = farthest;
    return cutTo(ray.from.x, ray.direction.x, lowest.x - MARGIN, highest.x + MARGIN, enters, leaves) &&
           cutTo(ray.from.y, ray.direction.y, lowest.y - MARGIN, highest.y + MARGIN, enters, leaves) &&
           cutTo(ray.from.z, ray.direction.z, lowest.z - MARGIN, highest.z + MARGIN, enters, leaves);
}

struct Meeting {
    float distance = 0, second = 0, third = 0;  // the shares of those corners
};

std::optional<Meeting> meetFront(const Ray& ray, const Vec3f& a, const Vec3f& b, const Vec3f& c) {
    const Vec3f ab = RR_vec3Sub(b, a), ac = RR_vec3Sub(c, a);
    const Vec3f across = RR_vec3Cross(ray.direction, ac);
    const float facing = RR_vec3Dot(ab, across);
    if (!(facing > 1e-9f)) {
        return std::nullopt;
    }
    const Vec3f from_a = RR_vec3Sub(ray.from, a);
    const float u = RR_vec3Dot(from_a, across) / facing;
    const Vec3f up = RR_vec3Cross(from_a, ab);
    const float v = RR_vec3Dot(ray.direction, up) / facing;
    const float distance = RR_vec3Dot(ac, up) / facing;
    if (u < 0 || v < 0 || u + v > 1 || distance < 0) {
        return std::nullopt;
    }
    return Meeting{distance, u, v};
}

// Calls `found` for each front that the ray meets nearer than `farthest`, which that may lower.
template <typename Found>
void meetCell(const WorldCell& cell, const Ray& ray, float& farthest, const Found& found) {
    const Ray local = {RR_vec3Sub(ray.from, cell.middle), ray.direction};
    if (!cell.exists || !meetsBox(local, cell.lowest, cell.highest, farthest)) {
        return;
    }
    const GroundMesh& mesh = cell.mesh;
    for (const GroundPart& part : mesh.parts) {
        for (std::uint32_t i = part.first_index; i + 2 < part.first_index + part.index_count; i += 3) {
            const Vertex& a = mesh.vertices[mesh.indices[i]];
            const Vertex& b = mesh.vertices[mesh.indices[i + 1]];
            const Vertex& c = mesh.vertices[mesh.indices[i + 2]];
            const std::optional<Meeting> met = meetFront(local, a.position, b.position, c.position);
            if (met && met->distance <= farthest) {
                found(part, i, *met);
            }
        }
    }
}

WorldHit hitOf(const WorldCell& cell, const Ray& ray, const GroundPart& part, std::uint32_t first, const Meeting& met) {
    const GroundMesh& mesh = cell.mesh;
    const std::uint32_t* const corners = &mesh.indices[first];
    const Vertex& a = mesh.vertices[corners[0]];
    const Vertex& b = mesh.vertices[corners[1]];
    const Vertex& c = mesh.vertices[corners[2]];
    WorldHit hit;
    hit.distance = met.distance;
    hit.position = RR_vec3Add(ray.from, RR_vec3Scale(ray.direction, met.distance));
    hit.normal = RR_vec3Cross(RR_vec3Sub(b.position, a.position), RR_vec3Sub(c.position, a.position));
    const float area = RR_vec3Normalize(hit.normal);
    const float picture_area = std::fabs((b.u - a.u) * (c.v - a.v) - (c.u - a.u) * (b.v - a.v));
    hit.tile = picture_area > 1e-6f ? std::clamp(std::sqrt(area / picture_area), 1.0f, 64.0f) : hit.tile;
    hit.part = &part;
    if (mesh.colors.size() == mesh.vertices.size() * 4) {
        for (std::size_t i = 0; i < hit.color.size(); i++) {
            const auto of = [&](std::uint32_t corner) { return static_cast<float>(mesh.colors[static_cast<std::size_t>(corner) * 4 + i]); };
            hit.color[i] = static_cast<std::uint8_t>(of(corners[0]) * (1 - met.second - met.third) + of(corners[1]) * met.second + of(corners[2]) * met.third);
        }
    }
    return hit;
}

}  // namespace

std::optional<WorldHit> meetWorld(const WorldMap& map, const Vec3f& from, const Vec3f& direction, float farthest) {
    const Ray ray = {from, direction};
    std::optional<WorldHit> nearest;
    for (const WorldCell& cell : map.cells) {
        meetCell(cell, ray, farthest, [&](const GroundPart& part, std::uint32_t first, const Meeting& met) {
            farthest = met.distance;
            nearest = hitOf(cell, ray, part, first, met);
        });
    }
    return nearest;
}

std::optional<WorldHit> standsOn(const WorldMap& map, float x, float y, float z) {
    constexpr float FROM = 5000, STEP = 2;  // metres; so much higher still counts as the same floor
    const Ray ray = {{x, y, FROM}, {0, 0, -1}};
    std::optional<WorldHit> below, above;
    const float half = static_cast<float>(map.width * map.cell_size) / (2 * GROUND_UNITS_PER_METRE);
    const float cell_size = static_cast<float>(map.cell_size) / GROUND_UNITS_PER_METRE;
    const auto column = [&](float place) { return static_cast<int>(std::floor((place + half) / cell_size)); };
    if (column(x) < 0 || column(y) < 0 || column(x) >= map.width || column(y) >= map.width) {
        return std::nullopt;
    }
    const WorldCell& cell = map.cell(column(x), column(y));
    float farthest = std::numeric_limits<float>::max();
    meetCell(cell, ray, farthest, [&](const GroundPart& part, std::uint32_t first, const Meeting& met) {
        const float height = FROM - met.distance;
        if (height <= z + STEP) {
            if (!below || height > below->position.z) {
                below = hitOf(cell, ray, part, first, met);
            }
        } else if (!above || height < above->position.z) {
            above = hitOf(cell, ray, part, first, met);
        }
    });
    return below ? below : above;
}
