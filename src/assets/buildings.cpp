#include "buildings.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <numeric>
#include <optional>
#include <set>
#include <tuple>
#include <utility>

namespace {

struct Triangle {
    TextId texture;
    std::array<Vertex, 3> corners;  // in the world
};

using Parts = std::vector<const Triangle*>;

// Which triangles touch each other, directly or through others.
class Groups {
public:
    explicit Groups(std::size_t count) : m_parents(count) { std::iota(m_parents.begin(), m_parents.end(), std::size_t{0}); }
    std::size_t of(std::size_t number) {
        while (m_parents[number] != number) {
            number = m_parents[number] = m_parents[m_parents[number]];
        }
        return number;
    }
    void join(std::size_t one, std::size_t other) { m_parents[of(one)] = of(other); }

private:
    std::vector<std::size_t> m_parents;
};

std::vector<Triangle> buildingTriangles(const WorldMap& world) {
    std::vector<Triangle> triangles;
    for (const WorldCell& cell : world.cells) {
        for (const GroundPart& part : cell.mesh.parts) {
            if (part.surface != Surface::BUILDING || part.texture == TextId()) {
                continue;
            }
            for (std::uint32_t i = part.first_index; i + 2 < part.first_index + part.index_count; i += 3) {
                Triangle& triangle = triangles.emplace_back();
                triangle.texture = part.texture;
                for (std::uint32_t corner = 0; corner < 3; corner++) {
                    triangle.corners[corner] = cell.mesh.vertices[cell.mesh.indices[i + corner]];
                    triangle.corners[corner].position = RR_vec3Add(triangle.corners[corner].position, cell.middle);
                }
            }
        }
    }
    return triangles;
}

float areaOf(const Triangle& triangle) {
    const auto& [a, b, c] = triangle.corners;
    return RR_vec3Length(RR_vec3Cross(RR_vec3Sub(b.position, a.position), RR_vec3Sub(c.position, a.position))) / 2;
}

// `triangles` are sorted by their textures: each is one part of the model.
Building buildingOf(const Parts& triangles) {
    Building building;
    DetailLevel& level = building.model.levels.emplace_back();
    level.bones.emplace_back();
    float most = 0, area = 0;
    for (const Triangle* const triangle : triangles) {
        if (level.parts.empty() || level.parts.back().texture != triangle->texture) {
            level.parts.emplace_back().texture = triangle->texture;
            level.parts.back().first_index = static_cast<std::uint32_t>(level.indices.size());
            area = 0;
        }
        area += areaOf(*triangle);
        if (area > most) {
            most = area;
            building.texture = triangle->texture;
        }
        for (const Vertex& corner : triangle->corners) {
            level.indices.push_back(static_cast<std::uint32_t>(level.vertices.size()));
            level.vertices.push_back(corner);
        }
        level.parts.back().index_count += 3;
    }
    measureModel(building.model);
    const Vec3f lowest = building.model.lowest, highest = building.model.highest;
    const Vec3f middle = {(lowest.x + highest.x) / 2, (lowest.y + highest.y) / 2, lowest.z};
    for (Vertex& vertex : level.vertices) {
        vertex.position = RR_vec3Sub(vertex.position, middle);
    }
    measureModel(building.model);
    return building;
}

struct Box {
    Vec3f lowest = {1e9f, 1e9f, 1e9f}, highest = {-1e9f, -1e9f, -1e9f};

    void add(const Vec3f& place) {
        lowest = {std::min(lowest.x, place.x), std::min(lowest.y, place.y), std::min(lowest.z, place.z)};
        highest = {std::max(highest.x, place.x), std::max(highest.y, place.y), std::max(highest.z, place.z)};
    }
    float height() const { return highest.z - lowest.z; }
    float floor() const { return (highest.x - lowest.x) * (highest.y - lowest.y); }
    bool touches(const Box& other) const {
        constexpr float NEAR = 0.5f;  // metres
        return lowest.x < other.highest.x + NEAR && other.lowest.x < highest.x + NEAR && lowest.y < other.highest.y + NEAR && other.lowest.y < highest.y + NEAR &&
               lowest.z < other.highest.z + NEAR && other.lowest.z < highest.z + NEAR;
    }
};

// Those that have a corner at the same place.
std::vector<Parts> joinAtCorners(const std::vector<Triangle>& triangles) {
    constexpr float SAME_PLACE = 0.05f;  // metres
    const auto rounded = [](float value) { return std::lround(value / SAME_PLACE); };
    Groups groups(triangles.size());
    std::map<std::tuple<long, long, long>, std::size_t> at_corner;
    for (std::size_t i = 0; i < triangles.size(); i++) {
        for (const Vertex& corner : triangles[i].corners) {
            const auto [first, is_new] = at_corner.try_emplace({rounded(corner.position.x), rounded(corner.position.y), rounded(corner.position.z)}, i);
            if (!is_new) {
                groups.join(i, first->second);
            }
        }
    }
    std::map<std::size_t, Parts> joined;
    for (std::size_t i = 0; i < triangles.size(); i++) {
        joined[groups.of(i)].push_back(&triangles[i]);
    }
    std::vector<Parts> buildings;
    for (auto& [group, parts] : joined) {
        buildings.push_back(std::move(parts));
    }
    return buildings;
}

// Roofs, awnings and signs that have no corner in common with their house: each goes to the smallest one that it touches.
void joinLowPieces(std::vector<Parts>& buildings) {
    constexpr float LOW = 5;  // metres
    std::vector<Box> boxes(buildings.size());
    for (std::size_t i = 0; i < buildings.size(); i++) {
        for (const Triangle* const triangle : buildings[i]) {
            for (const Vertex& corner : triangle->corners) {
                boxes[i].add(corner.position);
            }
        }
    }
    for (std::size_t i = 0; i < buildings.size(); i++) {
        if (boxes[i].height() >= LOW) {
            continue;
        }
        std::optional<std::size_t> house;
        for (std::size_t other = 0; other < buildings.size(); other++) {
            if (boxes[other].height() >= LOW && boxes[i].touches(boxes[other]) && (!house || boxes[other].floor() < boxes[*house].floor())) {
                house = other;
            }
        }
        if (house) {
            Parts& parts = buildings[*house];
            parts.insert(parts.end(), buildings[i].begin(), buildings[i].end());
            buildings[i].clear();
        }
    }
    std::erase_if(buildings, [](const Parts& parts) { return parts.empty(); });
}

}  // namespace

std::vector<Building> findBuildings(const WorldMap& world) {
    const std::vector<Triangle> triangles = buildingTriangles(world);
    std::vector<Parts> joined = joinAtCorners(triangles);
    joinLowPieces(joined);
    std::vector<Building> buildings;
    std::set<std::vector<TextId>> known;  // their pictures
    for (Parts& parts : joined) {
        std::ranges::stable_sort(parts, {}, &Triangle::texture);
        Building building = buildingOf(parts);
        std::vector<TextId> pictures;
        for (const ModelPart& part : building.model.levels.front().parts) {
            pictures.push_back(part.texture);
        }
        if (known.insert(std::move(pictures)).second) {
            buildings.push_back(std::move(building));
        }
    }
    std::ranges::stable_sort(buildings, {}, &Building::texture);
    return buildings;
}
