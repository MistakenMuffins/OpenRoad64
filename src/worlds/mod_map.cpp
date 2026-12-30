#include "mod_map.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <format>
#include <set>
#include <tuple>
#include <utility>

#include "core/json.hpp"

namespace {

constexpr std::size_t LONGEST_NAME = 40;  // bytes
constexpr int CELL_SIZE = 1000;           // ground units, as the original's
constexpr float CELL_METRES = static_cast<float>(CELL_SIZE) / GROUND_UNITS_PER_METRE;
constexpr int MOST_CELLS = 250;           // each way: the original's physics keeps their numbers in a byte
constexpr float HIGHEST = 4000;           // metres: what a corner of the ground can hold
constexpr float STEEPEST_GROUND = 0.35f;  // the normal's z. What is steeper is a wall

constexpr std::array<std::pair<std::string_view, Surface>, 11> SURFACES = {{
    {"road", Surface::ROAD},
    {"dirt_road", Surface::DIRT_ROAD},
    {"shoulder_dirt", Surface::SHOULDER_DIRT},
    {"shoulder_grass", Surface::SHOULDER_GRASS},
    {"shoulder_rock", Surface::SHOULDER_ROCK},
    {"dirt", Surface::DIRT},
    {"grass", Surface::GRASS},
    {"rock", Surface::ROCK},
    {"water", Surface::WATER},
    {"building", Surface::BUILDING},
    {"trees", Surface::TREES},
}};
constexpr std::string_view WALL = "wall", NOTHING = "none";

// For materials that the file doesn't name. The first that fits counts.
constexpr std::array<std::pair<std::string_view, std::string_view>, 13> SOUNDS_LIKE = {{
    {"dirt_road", "dirt_road"}, {"road", "road"},   {"asphalt", "road"}, {"street", "road"}, {"pavement", "road"}, {"dirt", "dirt"}, {"sand", "dirt"},
    {"mud", "dirt"},            {"grass", "grass"}, {"rock", "rock"},    {"stone", "rock"},  {"water", "water"},   {"wall", "wall"},
}};

std::optional<GroundUse> useNamed(std::string_view name) {
    if (name == WALL) {
        return GroundUse{Surface::BUILDING, true};
    }
    if (name == NOTHING) {
        return GroundUse{};
    }
    const auto found = std::ranges::find(SURFACES, name, [](const auto& entry) { return entry.first; });
    return found != SURFACES.end() ? std::optional(GroundUse{found->second, false}) : std::nullopt;
}

bool isGoodName(const std::string& name) {
    return !name.empty() && name.size() <= LONGEST_NAME && std::ranges::none_of(name, [](char c) { return static_cast<unsigned char>(c) < ' '; });
}

// The same entries as in a world.json are read by the same code.
WorldFile worldWith(Json::Object entries, std::vector<std::string>& problems) {
    return readWorld(writeJson(Json{std::move(entries)}), problems).value_or(WorldFile());
}

// --- The ground ---

struct GroundTriangle3 {
    std::array<Vec3f, 3> corners;  // counterclockwise seen from the front
    std::array<std::array<std::uint8_t, 3>, 3> colors;
    GroundUse use;
};

int cellColumn(float metres, int width) { return std::clamp(static_cast<int>(std::floor(metres / CELL_METRES)) + width / 2, 0, width - 1); }

// What is made for one cell before its lists are written.
struct CellPlan {
    std::map<std::tuple<std::size_t, std::size_t, Surface>, std::vector<std::uint32_t>> drawn;  // by file and texture: corners in the mesh
    std::map<std::tuple<std::size_t, std::uint32_t>, std::uint32_t> drawn_corners;              // by file and number there
    std::vector<std::size_t> solid;                                                             // numbers of triangles
};

// In whole ground units, so that no gaps come between triangles that meet.
float whole(float value) { return std::round(value); }

// Whether the triangle reaches into the box, looked at from above.
bool reachesInto(const std::array<Vec3f, 3>& corners, float left, float bottom, float size) {
    const float right = left + size, top = bottom + size;
    const auto [min_x, max_x] = std::minmax({corners[0].x, corners[1].x, corners[2].x});
    const auto [min_y, max_y] = std::minmax({corners[0].y, corners[1].y, corners[2].y});
    if (max_x < left || min_x > right || max_y < bottom || min_y > top) {
        return false;
    }
    const float turn = (corners[1].x - corners[0].x) * (corners[2].y - corners[0].y) - (corners[1].y - corners[0].y) * (corners[2].x - corners[0].x);
    const float way = turn >= 0 ? 1.0f : -1.0f;
    for (std::size_t i = 0; i < 3; i++) {
        const Vec3f &a = corners[i], &b = corners[(i + 1) % 3];
        // The box's corner that lies furthest to the inner side of this edge.
        const float nx = -(b.y - a.y) * way, ny = (b.x - a.x) * way;
        if (((nx >= 0 ? right : left) - a.x) * nx + ((ny >= 0 ? top : bottom) - a.y) * ny < 0) {
            return false;
        }
    }
    return true;
}

void addSolids(WorldCell& cell, const std::vector<GroundTriangle3>& triangles, const std::vector<std::size_t>& solid) {
    constexpr float SQUARE_METRES = CELL_METRES / WorldCell::SQUARES;
    constexpr float REACH = 0.5f;  // a square also knows what is just beside it
    std::vector<std::optional<std::array<std::uint32_t, 3>>> ground(solid.size());
    std::vector<std::uint32_t> walls(solid.size());
    for (std::size_t i = 0; i < solid.size(); i++) {
        const GroundTriangle3& triangle = triangles[solid[i]];
        if (triangle.use.is_wall) {
            walls[i] = static_cast<std::uint32_t>(cell.walls.size());
            Wall& wall = cell.walls.emplace_back();
            wall.kind = WallKind::TRIANGLE;
            wall.a = triangle.corners[0];
            wall.b = triangle.corners[1];
            wall.c = triangle.corners[2];
            continue;
        }
        std::array<std::uint32_t, 3> numbers;
        for (const std::size_t corner : {0u, 2u, 1u}) {  // clockwise seen from above
            const Vec3f& place = triangle.corners[corner];
            numbers[corner == 0 ? 0 : 3 - corner] = static_cast<std::uint32_t>(cell.ground_corners.size());
            cell.ground_corners.push_back({whole((place.x - cell.middle.x) * GROUND_UNITS_PER_METRE), whole((place.y - cell.middle.y) * GROUND_UNITS_PER_METRE),
                                           whole(place.z * 2 * GROUND_UNITS_PER_METRE), triangle.colors[corner]});
        }
        const GroundCorner &a = cell.ground_corners[numbers[0]], &b = cell.ground_corners[numbers[1]], &c = cell.ground_corners[numbers[2]];
        if ((b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x) < 0) {  // else rounding left nothing of it
            ground[i] = numbers;
        }
    }
    cell.squares.resize(static_cast<std::size_t>(WorldCell::SQUARES) * WorldCell::SQUARES);
    for (int x = 0; x < WorldCell::SQUARES; x++) {
        for (int y = 0; y < WorldCell::SQUARES; y++) {
            const float left = cell.middle.x - CELL_METRES / 2 + static_cast<float>(x) * SQUARE_METRES - REACH;
            const float bottom = cell.middle.y - CELL_METRES / 2 + static_cast<float>(y) * SQUARE_METRES - REACH;
            std::map<Surface, std::vector<std::array<std::uint32_t, 3>>> here;
            CellSquare& square = cell.squares[static_cast<std::size_t>(x) * WorldCell::SQUARES + static_cast<std::size_t>(y)];
            square.walls.first = static_cast<std::uint32_t>(cell.wall_numbers.size());
            for (std::size_t i = 0; i < solid.size(); i++) {
                const GroundTriangle3& triangle = triangles[solid[i]];
                if (!reachesInto(triangle.corners, left, bottom, SQUARE_METRES + 2 * REACH)) {
                    continue;
                }
                if (triangle.use.is_wall) {
                    cell.wall_numbers.push_back(walls[i]);
                } else if (ground[i]) {
                    here[*triangle.use.surface].push_back(*ground[i]);
                }
            }
            square.walls.count = static_cast<std::uint32_t>(cell.wall_numbers.size()) - square.walls.first;
            square.ground = {static_cast<std::uint32_t>(cell.ground_groups.size()), static_cast<std::uint32_t>(here.size())};
            for (const auto& [surface, found] : here) {
                cell.ground_groups.push_back({surface, static_cast<std::uint32_t>(cell.ground_triangles.size()), static_cast<std::uint32_t>(found.size())});
                cell.ground_triangles.insert(cell.ground_triangles.end(), found.begin(), found.end());
            }
        }
    }
}

void addDrawn(WorldCell& cell, const TextId& map, std::span<const GlbModel> grounds, const CellPlan& plan) {
    GroundMesh& mesh = cell.mesh;
    mesh.vertices.resize(plan.drawn_corners.size());
    mesh.colors.resize(plan.drawn_corners.size() * 4);
    cell.lowest = {1e9f, 1e9f, 1e9f};
    cell.highest = {-1e9f, -1e9f, -1e9f};
    for (const auto& [from, number] : plan.drawn_corners) {
        const auto& [file, corner] = from;
        Vertex& vertex = mesh.vertices[number];
        vertex = grounds[file].model.levels.front().vertices[corner];
        vertex.position = RR_vec3Sub(vertex.position, cell.middle);
        for (float Vec3f::*const part : {&Vec3f::x, &Vec3f::y, &Vec3f::z}) {
            cell.lowest.*part = std::min(cell.lowest.*part, vertex.position.*part);
            cell.highest.*part = std::max(cell.highest.*part, vertex.position.*part);
        }
        for (std::size_t i = 0; i < 4; i++) {
            const std::vector<std::uint8_t>& colors = grounds[file].colors;
            mesh.colors[number * 4 + i] = i < 3 && !colors.empty() ? colors[corner * 4 + i] : 255;
        }
    }
    // What one sees through comes last, as the original has it.
    for (const bool see_through : {false, true}) {
        for (const auto& [kind, corners] : plan.drawn) {
            const auto& [file, texture, surface] = kind;
            if ((grounds[file].textures[texture].draw_mode == DrawMode::SEE_THROUGH) == see_through) {
                mesh.parts.push_back({groundTexture(map, file, texture), surface, static_cast<std::uint32_t>(mesh.indices.size()), static_cast<std::uint32_t>(corners.size())});
                mesh.indices.insert(mesh.indices.end(), corners.begin(), corners.end());
            }
        }
    }
}

}  // namespace

std::optional<MapFile> readMap(std::string_view text, std::vector<std::string>& problems) {
    std::string error;
    const std::optional<Json> json = parseJson(text, error);
    const Json::Object* const entries = json ? json->as<Json::Object>() : nullptr;
    if (entries == nullptr) {
        problems.push_back(json ? "the file has to be an object" : error);
        return std::nullopt;
    }
    MapFile file;
    Json::Object world, races;
    bool is_whole = true;
    const auto fail = [&](std::string why) {
        problems.push_back(std::move(why));
        is_whole = false;
    };
    for (const auto& [name, value] : *entries) {
        if (name == "name" || name == "picture") {
            const std::string* const found = value.as<std::string>();
            (name == "name" ? file.name : file.picture) = found != nullptr ? *found : "";
        } else if (name == "ground" || name == "solid") {
            const Json::List* const list = value.as<Json::List>();
            std::vector<std::string>& files = name == "ground" ? file.grounds : file.solids;
            for (const Json& entry : list != nullptr ? *list : Json::List()) {
                const std::string* const path = entry.as<std::string>();
                files.push_back(path != nullptr ? *path : "");
            }
        } else if (name == "surfaces") {
            const Json::Object* const list = value.as<Json::Object>();
            for (const auto& [material, use] : list != nullptr ? *list : Json::Object()) {
                const std::string* const word = use.as<std::string>();
                if (const std::optional<GroundUse> known = word != nullptr ? useNamed(*word) : std::nullopt) {
                    file.surfaces[material] = *known;
                } else {
                    problems.push_back(std::format("surfaces: '{}' has a kind of ground that isn't known", material.substr(0, LONGEST_NAME)));
                }
            }
        } else if (name == "races") {
            races.emplace_back("roads", value);
        } else if (name == "roads" || name == "props" || name == "zones" || name == "objects") {
            world.emplace_back(name, value);
        } else {
            problems.push_back("unknown entry '" + name.substr(0, LONGEST_NAME) + "'");
        }
    }
    if (!isGoodName(file.name)) {
        fail(std::format("it needs a 'name' of at most {} letters", LONGEST_NAME));
    }
    if (file.grounds.empty() || file.grounds.size() > MapFile::MOST_GROUNDS || std::ranges::any_of(file.grounds, &std::string::empty)) {
        fail(std::format("it needs a 'ground': a list of 1 to {} .glb files", MapFile::MOST_GROUNDS));
    }
    if (file.solids.size() > MapFile::MOST_GROUNDS || std::ranges::any_of(file.solids, &std::string::empty)) {
        fail(std::format("'solid' has to be a list of at most {} .glb files", MapFile::MOST_GROUNDS));
    }
    file.races = worldWith(std::move(races), problems).roads;
    file.world = worldWith(std::move(world), problems);
    for (WorldRoad& road : file.world.roads) {
        if (std::exchange(road.is_race, false)) {
            file.races.push_back(road);
        }
    }
    if (file.races.empty() || file.races.size() > MapFile::MOST_RACES) {
        fail(std::format("it needs 1 to {} races, or roads with \"race\": true", MapFile::MOST_RACES));
    }
    for (WorldRoad& race : file.races) {
        race.is_race = true;
    }
    return is_whole ? std::optional(std::move(file)) : std::nullopt;
}

GroundUse useOf(const MapFile& file, const std::string& material) {
    if (const auto found = file.surfaces.find(material); found != file.surfaces.end()) {
        return found->second;
    }
    std::string name = material;
    std::ranges::transform(name, name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    const auto like = std::ranges::find_if(SOUNDS_LIKE, [&](const auto& entry) { return name.find(entry.first) != std::string::npos; });
    return useNamed(like != SOUNDS_LIKE.end() ? like->second : "grass").value();
}

TextId groundTexture(const TextId& map, std::size_t ground, std::size_t texture) {
    return TextId::parse(std::format("{}_ground_{}_{}", map.text(), ground + 1, texture + 1)).value_or(TextId());
}

std::optional<WorldMap> buildGround(const TextId& map, const MapFile& file, std::span<const GlbModel> grounds, const std::vector<ObjectKind>& kinds, std::string& problem) {
    float farthest = 0;
    for (const GlbModel& ground : grounds) {
        for (const Vertex& vertex : ground.model.levels.front().vertices) {
            farthest = std::max({farthest, std::fabs(vertex.position.x), std::fabs(vertex.position.y)});
            if (std::fabs(vertex.position.z) > HIGHEST) {
                problem = std::format("its ground is higher or deeper than {} metres", HIGHEST);
                return std::nullopt;
            }
        }
    }
    WorldMap world;
    world.cell_size = CELL_SIZE;
    world.width = 2 * (static_cast<int>(farthest / CELL_METRES) + 2);  // with an empty cell around it
    if (world.width > MOST_CELLS) {
        problem = std::format("its ground goes further than {:.0f} metres from the middle", static_cast<float>(MOST_CELLS / 2 - 2) * CELL_METRES);
        return std::nullopt;
    }
    world.object_kinds = kinds;
    const auto width = static_cast<std::size_t>(world.width);
    std::vector<CellPlan> plans(width * width);
    std::vector<GroundTriangle3> triangles;
    bool has_ground = false;
    for (std::size_t from = 0; from < grounds.size(); from++) {
        const GlbModel& ground = grounds[from];
        const DetailLevel& level = ground.model.levels.front();
        const bool is_seen = from < file.grounds.size(), is_solid = file.solids.empty() || !is_seen;
        for (const ModelPart& part : level.parts) {
            std::size_t texture = 0;
            while (texture + 1 < ground.textures.size() && glbTexture(texture) != part.texture) {
                texture++;
            }
            const GroundUse use = useOf(file, ground.materials[texture]);
            for (std::uint32_t i = part.first_index; i + 2 < part.first_index + part.index_count; i += 3) {
                const std::array<std::uint32_t, 3> numbers = {level.indices[i], level.indices[i + 1], level.indices[i + 2]};
                GroundTriangle3 triangle;
                triangle.use = use;
                for (std::size_t corner = 0; corner < 3; corner++) {
                    triangle.corners[corner] = level.vertices[numbers[corner]].position;
                    for (std::size_t c = 0; c < 3; c++) {
                        triangle.colors[corner][c] = ground.colors.empty() ? 255 : ground.colors[numbers[corner] * 4 + c];
                    }
                }
                const auto& [a, b, c] = triangle.corners;
                if (is_seen) {
                    const int x = cellColumn((a.x + b.x + c.x) / 3, world.width), y = cellColumn((a.y + b.y + c.y) / 3, world.width);
                    CellPlan& drawn_in = plans[static_cast<std::size_t>(x) * width + static_cast<std::size_t>(y)];
                    std::vector<std::uint32_t>& drawn = drawn_in.drawn[{from, texture, use.surface.value_or(Surface::NONE)}];
                    for (const std::uint32_t number : numbers) {
                        drawn.push_back(drawn_in.drawn_corners.try_emplace({from, number}, static_cast<std::uint32_t>(drawn_in.drawn_corners.size())).first->second);
                    }
                }
                // The back of a material that is seen from both sides comes right behind its front.
                const bool is_back = i >= part.first_index + 3 && level.indices[i - 3] == numbers[0] && level.indices[i - 2] == numbers[2] && level.indices[i - 1] == numbers[1];
                Vec3f normal = RR_vec3Cross(RR_vec3Sub(b, a), RR_vec3Sub(c, a));
                if (!is_solid || !use.surface || is_back || RR_vec3Dot(normal, normal) < 1e-8f) {
                    continue;
                }
                RR_vec3Normalize(normal);
                triangle.use.is_wall |= normal.z < STEEPEST_GROUND;
                has_ground |= !triangle.use.is_wall;
                const auto [min_x, max_x] = std::minmax({a.x, b.x, c.x});
                const auto [min_y, max_y] = std::minmax({a.y, b.y, c.y});
                for (int cell_x = cellColumn(min_x - 1, world.width); cell_x <= cellColumn(max_x + 1, world.width); cell_x++) {
                    for (int cell_y = cellColumn(min_y - 1, world.width); cell_y <= cellColumn(max_y + 1, world.width); cell_y++) {
                        const float left = static_cast<float>(cell_x - world.width / 2) * CELL_METRES - 1, bottom = static_cast<float>(cell_y - world.width / 2) * CELL_METRES - 1;
                        if (reachesInto(triangle.corners, left, bottom, CELL_METRES + 2)) {
                            plans[static_cast<std::size_t>(cell_x) * width + static_cast<std::size_t>(cell_y)].solid.push_back(triangles.size());
                        }
                    }
                }
                triangles.push_back(triangle);
            }
        }
    }
    if (!has_ground) {
        problem = "nothing in its ground is flat enough to ride on";
        return std::nullopt;
    }
    world.cells.resize(plans.size());
    for (std::size_t number = 0; number < plans.size(); number++) {
        const CellPlan& plan = plans[number];
        if (plan.solid.empty() && plan.drawn.empty()) {
            continue;
        }
        WorldCell& cell = world.cells[number];
        cell.exists = true;
        cell.area = 0;  // all of it is seen, also islands
        cell.middle = {(static_cast<float>(number / width) - static_cast<float>(width) / 2 + 0.5f) * CELL_METRES,
                       (static_cast<float>(number % width) - static_cast<float>(width) / 2 + 0.5f) * CELL_METRES, 0};
        addDrawn(cell, map, grounds, plan);
        addSolids(cell, triangles, plan.solid);
    }
    return world;
}
