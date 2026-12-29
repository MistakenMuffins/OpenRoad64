// Maps of mods: their files, and the world that is made of a ground. All of it is made up here and needs no ROM.
#include <cmath>
#include <numbers>

#include "../check_test.hpp"
#include "game/race/track_path.hpp"
#include "road_checks.hpp"
#include "worlds/mod_map.hpp"
#include "worlds/road_ground.hpp"

namespace {

const TextId MAP = *TextId::parse("test_mod:map_hollow");
constexpr float HALF = 600, STEP = 20;  // metres
constexpr float RING = 350, ROAD_HALF = 8;
constexpr float CLIFF_X = 500, CLIFF_HEIGHT = 30;

float heightAt(float x, float y) { return 6 * std::sin(x / 90) + 5 * std::cos(y / 110); }

const char* const TEXT = R"({
    "name": "Pine Hollow", "picture": "images/hollow.png", "ground": ["models/hollow.glb"],
    "surfaces": { "Loop": "road", "Cliff": "wall", "Leaves": "none" },
    "races": [{ "name": "Hollow loop", "loop": true, "width": 16,
                "points": [[350, 0, 0], [247, 247, 0], [0, 350, 0], [-247, 247, 0], [-350, 0, 0], [-247, -247, 0], [0, -350, 0], [247, -247, 0]] }]
})";

// Hills with a ring that is called a road, and a cliff that stands across them.
GlbModel makeGround() {
    GlbModel ground;
    DetailLevel level;
    level.bones.emplace_back();
    ground.materials = {"Meadow grass", "Loop", "Cliff"};
    ground.textures.resize(3);
    std::array<std::vector<std::uint32_t>, 3> kinds;
    const int count = static_cast<int>(2 * HALF / STEP);
    for (int x = 0; x <= count; x++) {
        for (int y = 0; y <= count; y++) {
            Vertex vertex;
            vertex.position = {static_cast<float>(x) * STEP - HALF, static_cast<float>(y) * STEP - HALF, 0};
            vertex.position.z = heightAt(vertex.position.x, vertex.position.y);
            level.vertices.push_back(vertex);
        }
    }
    for (int x = 0; x < count; x++) {
        for (int y = 0; y < count; y++) {
            const auto a = static_cast<std::uint32_t>(x * (count + 1) + y), b = a + static_cast<std::uint32_t>(count) + 1;
            const float from_middle = std::hypot((static_cast<float>(x) + 0.5f) * STEP - HALF, (static_cast<float>(y) + 0.5f) * STEP - HALF);
            std::vector<std::uint32_t>& kind = kinds[std::fabs(from_middle - RING) < ROAD_HALF + STEP ? 1 : 0];
            kind.insert(kind.end(), {a, b, b + 1, a, b + 1, a + 1});
        }
    }
    const auto first = static_cast<std::uint32_t>(level.vertices.size());
    for (const auto& [y, up] : {std::pair{-100.0f, 0.0f}, {100.0f, 0.0f}, {100.0f, CLIFF_HEIGHT}, {-100.0f, CLIFF_HEIGHT}}) {
        level.vertices.push_back({{CLIFF_X, y, heightAt(CLIFF_X, y) + up}, {}, 0, 0});
    }
    kinds[2] = {first, first + 2, first + 1, first, first + 3, first + 2};
    for (std::size_t i = 0; i < kinds.size(); i++) {
        level.parts.push_back({0, glbTexture(i), SkinPicture::NONE, static_cast<std::uint32_t>(level.indices.size()), static_cast<std::uint32_t>(kinds[i].size())});
        level.indices.insert(level.indices.end(), kinds[i].begin(), kinds[i].end());
    }
    ground.model.levels.push_back(std::move(level));
    return ground;
}

void testFile() {
    std::vector<std::string> problems;
    const std::optional<MapFile> file = readMap(TEXT, problems);
    expect(file && problems.empty(), "a map's file is read");
    expect(file && file->name == "Pine Hollow" && file->picture == "images/hollow.png" && file->grounds.size() == 1, "its name, picture and ground");
    expect(file && file->races.size() == 1 && file->races[0].is_loop && file->races[0].is_race, "its race");
    expect(file && useOf(*file, "Loop").surface == Surface::ROAD && useOf(*file, "Cliff").is_wall && !useOf(*file, "Leaves").surface, "the materials that it names");
    expect(file && useOf(*file, "Old Asphalt").surface == Surface::ROAD && useOf(*file, "whatever").surface == Surface::GRASS, "and those that it doesn't");

    problems.clear();
    const std::optional<MapFile> over_road = readMap(R"({"name": "A", "ground": ["a.glb"], "roads": [{"name": "R", "race": true, "points": [[0,0,0],[400,0,0]]}]})", problems);
    expect(over_road && over_road->races.size() == 1 && over_road->world.roads.size() == 1 && !over_road->world.roads[0].is_race, "a race over a road that is laid");
    for (const char* const wrong : {"", "[]", "{}", R"({"name": "A", "ground": [], "races": []})", R"({"name": "A", "ground": ["a.glb"]})", R"({"name": 3, "ground": [1], "races": 2})"}) {
        problems.clear();
        expect(!readMap(wrong, problems) && !problems.empty(), "no map, and it says why");
    }
}

void testGround() {
    std::vector<std::string> problems;
    const MapFile file = *readMap(TEXT, problems);
    const GlbModel ground = makeGround();
    std::string problem;
    const std::optional<WorldMap> map = buildGround(MAP, file, std::span(&ground, 1), {}, problem);
    expect(map.has_value() && problem.empty(), "the ground becomes a world");
    if (!map) {
        return;
    }
    expect(map->areaAt(0, 0) == 0 && map->areaAt(-HALF + 1, HALF - 1) == 0 && map->areaAt(HALF + 600, 0) == WorldCell::NO_AREA, "all of it is one area, and it ends");

    std::size_t drawn = 0, damaged = 0, not_cliff = 0;
    for (const WorldCell& cell : map->cells) {
        drawn += cell.mesh.indices.size();
        for (const std::uint32_t index : cell.mesh.indices) {
            damaged += index < cell.mesh.vertices.size() ? 0 : 1;
        }
    }
    expect(damaged == 0, "all corners are there");
    expect(drawn == ground.model.levels.front().indices.size(), "each triangle is drawn once");

    // Everywhere the ground is as high as it was made. Its corners are rounded, and between them it is flat.
    int wrong = 0;
    for (float x = -HALF + 7; x < HALF - 5; x += 31) {
        for (float y = -HALF + 3; y < HALF - 5; y += 29) {
            const std::optional<GroundSample> sample = groundNear(*map, x, y, heightAt(x, y));
            wrong += !sample || std::fabs(sample->height - heightAt(x, y)) > 0.6f ? 1 : 0;
        }
    }
    expect(wrong == 0, "the ground is as high as it was made");

    RideTuning tuning;
    const Ground physics = {*map, tuning.surfaces};
    for (const auto& [a, b] : {std::pair{Vec2f{-590, 33}, Vec2f{590, 41}}, {Vec2f{12, -590}, Vec2f{-20, 590}}, {Vec2f{-500, -500}, Vec2f{500, 480}}}) {
        const RollResult rolled = roll(physics, a, b, heightAt(a.x, a.y), 0.3f);
        std::printf("      %d gaps, the highest bump %.2f m, %.3f on the road\n", rolled.gaps, rolled.highest_bump, rolled.road_part);
        expect(rolled.gaps == 0 && rolled.bumps == 0 && rolled.road_part > 0, "a wheel rolls over it, also from cell to cell");
    }

    std::size_t walls = 0;
    for (const WorldCell& cell : map->cells) {
        walls += cell.walls.size();
        for (const Wall& wall : cell.walls) {
            not_cliff += wall.kind == WallKind::TRIANGLE && std::fabs(wall.a.x - CLIFF_X) < 0.01f ? 0 : 1;
        }
    }
    expect(walls > 0 && not_cliff == 0, "the cliff is solid, and nothing else");

    const RoadShape shape = shapeRoad(*map, file.races.front());
    const std::optional<Track> track = trackOf(file.races.front(), shape);
    const std::shared_ptr<const TrackPath> path = track ? buildTrackPath(*track, physics) : nullptr;
    expect(path != nullptr && path->start != 0, "one can race round it");
    if (path) {
        std::printf("      a lap of %.0f m\n", path->lap_length);
        expect(std::fabs(path->lap_length - 2 * std::numbers::pi_v<float> * RING) < 150, "as long as the ring");
    }
}

// A second ground that nobody sees, and that is the one to ride on.
void testSolid() {
    constexpr float HIGHER = 3;
    std::vector<std::string> problems;
    MapFile file = *readMap(R"({"name": "A", "ground": ["seen.glb"], "solid": ["solid.glb"], "surfaces": { "Loop": "road", "Cliff": "wall" }, "races": [{"name": "R", "points": [[0,0,0],[400,0,0]]}]})", problems);
    expect(problems.empty() && file.solids.size() == 1, "a map's file can have a solid ground");
    std::vector<GlbModel> grounds = {makeGround(), makeGround()};
    for (Vertex& vertex : grounds[1].model.levels.front().vertices) {
        vertex.position.z += HIGHER;
    }
    std::string problem;
    const std::optional<WorldMap> map = buildGround(MAP, file, grounds, {}, problem);
    expect(map.has_value(), "it becomes a world");
    if (!map) {
        return;
    }
    std::size_t drawn = 0, wrong = 0;
    float highest = 0;
    for (const WorldCell& cell : map->cells) {
        drawn += cell.mesh.indices.size();
        for (const Wall& wall : cell.walls) {
            highest = std::max({highest, wall.a.z, wall.b.z, wall.c.z});
        }
    }
    for (float x = -HALF + 7; x < HALF - 5; x += 31) {
        const std::optional<GroundSample> sample = groundNear(*map, x, 40, heightAt(x, 40) + HIGHER);
        wrong += !sample || std::fabs(sample->height - heightAt(x, 40) - HIGHER) > 0.6f ? 1 : 0;
    }
    expect(drawn == grounds[0].model.levels.front().indices.size(), "only the other one is drawn");
    expect(wrong == 0 && std::fabs(highest - heightAt(CLIFF_X, 100) - CLIFF_HEIGHT - HIGHER) < 1, "and this one is ridden on, with its walls");
}

void testLimits() {
    std::vector<std::string> problems;
    const MapFile file = *readMap(TEXT, problems);
    std::string problem;
    GlbModel far_away = makeGround();
    far_away.model.levels.front().vertices.front().position.x = -40000;
    expect(!buildGround(MAP, file, std::span(&far_away, 1), {}, problem) && !problem.empty(), "too large");
    GlbModel steep = makeGround();
    steep.materials = {"Cliff", "Cliff", "Cliff"};
    problem.clear();
    expect(!buildGround(MAP, file, std::span(&steep, 1), {}, problem) && !problem.empty(), "nothing to ride on");
}

}  // namespace

int main() {
    const ConsoleFloats float_mode;
    testFile();
    testGround();
    testSolid();
    testLimits();
    return finishTest("mod_map_test");
}
