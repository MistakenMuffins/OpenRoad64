// How high the road is, and what is a bridge, on made-up maps: a mod's map can have things that the original's doesn't.
#include <cmath>
#include <functional>
#include <vector>

#include "../check_test.hpp"
#include "made_up_world.hpp"

namespace {

constexpr float NOTHING = -1000;  // no ground there
constexpr float START = -1850, FINISH = 1750;

using Height = std::function<float(float y)>;

// The road's column of cells, in rows of 4 m: the road on `road`, and other ground on `below`.
WorldMap makeRoadMap(const Height& road, const Height& below, int metres_between_nodes) {
    using namespace made_up;
    constexpr int ROW = 16;  // ground units
    constexpr int HALF = CELL_METRES * GROUND_UNITS_PER_METRE / 2;
    WorldMap map = makeMap();
    for (int number = 0; number < WIDTH; number++) {
        WorldCell& cell = map.cells[static_cast<std::size_t>(WIDTH / 2 * WIDTH + number)];
        cell.ground_corners.clear();
        cell.ground_triangles.clear();
        cell.ground_groups.clear();
        const auto add_ground = [&](Surface surface, std::int16_t half_width, const Height& height) {
            const auto first = static_cast<std::uint32_t>(cell.ground_triangles.size());
            for (int y = -HALF; y < HALF; y += ROW) {
                const float z = height(cell.middle.y + static_cast<float>(y + ROW / 2) / GROUND_UNITS_PER_METRE);
                if (z == NOTHING) {
                    continue;
                }
                const auto corner = static_cast<std::uint32_t>(cell.ground_corners.size());
                const auto add_corner = [&](int x, int at_y) {
                    cell.ground_corners.push_back({static_cast<std::int16_t>(x), static_cast<std::int16_t>(at_y), static_cast<std::int16_t>(z * 8), {128, 128, 128}});
                };
                add_corner(-half_width, y);
                add_corner(-half_width, y + ROW);
                add_corner(half_width, y + ROW);
                add_corner(half_width, y);
                cell.ground_triangles.push_back({corner, corner + 1, corner + 2});
                cell.ground_triangles.push_back({corner, corner + 2, corner + 3});
            }
            cell.ground_groups.push_back({surface, first, static_cast<std::uint32_t>(cell.ground_triangles.size()) - first});
        };
        add_ground(Surface::ROAD, 28, road);
        add_ground(Surface::GRASS, HALF, below);
    }
    map.roads.nodes.clear();
    const int nodes = static_cast<int>(NORTH_END - SOUTH_END) / metres_between_nodes;
    for (int i = 0; i <= nodes; i++) {
        RoadNode node;
        node.type = i % 2 == 0 ? RoadNodeType::POINT : RoadNodeType::CONTROL_POINT;
        node.left_width = node.right_width = 45;
        node.x = ROAD_X;
        node.y = SOUTH_END + static_cast<float>(i * metres_between_nodes);
        map.roads.nodes.push_back(node);
    }
    map.roads.ends = {0, nodes};
    return map;
}

struct Level {
    float height = 0;
    bool is_bridge = false;
};
Level levelAt(const TrackPath& path, const Ground& ground, float y) {
    for (int node = 0; node <= path.end; node += 2) {
        const Bezier2 curve = path.nodeCurve(node);
        if (y >= curve.a.y && y < curve.b.y) {
            const float t = (y - curve.a.y) / (curve.b.y - curve.a.y);  // the control points are in the middle
            return {roadHeight(path, ground, node, t), path.is_bridge[static_cast<std::size_t>(node / 2)] != 0};
        }
    }
    return {NOTHING, false};
}

struct Check {
    float y;
    float height;
    bool is_bridge;
    const char* what;
};
void test(const char* name, const Height& road, const Height& below, int metres_between_nodes, const std::vector<Check>& checks) {
    const RideTuning tuning = made_up::makeRideTuning();
    const WorldMap map = makeRoadMap(road, below, metres_between_nodes);
    const std::shared_ptr<const TrackPath> path = made_up::makePath(map, tuning, START, FINISH);
    expect(path != nullptr, name);
    if (!path) {
        return;
    }
    const Ground ground = {map, tuning.surfaces};
    for (const Check& check : checks) {
        const Level level = levelAt(*path, ground, check.y);
        std::printf("      at %.0f m: height %.1f, %s\n", check.y, level.height, level.is_bridge ? "a bridge" : "no bridge");
        expect(std::fabs(level.height - check.height) < 0.3f && level.is_bridge == check.is_bridge, check.what);
    }
}

bool isBetween(float y, float from, float to) { return y > from && y < to; }

}  // namespace

int main() {
    const auto flat = [](float) { return 0.0f; };
    const auto nothing = [](float) { return NOTHING; };
    const auto valley = [](float y) { return isBetween(y, -600, -400) ? -30.0f : NOTHING; };

    test("a bridge over a valley", flat, valley, 20, {{-900, 0, false, "the road before it"}, {-500, 0, true, "on the bridge"}, {-100, 0, false, "and behind it"}});
    // Wherever it is below the long curve.
    for (const float at : {-1020.0f, -1016.0f, -1012.0f, -1008.0f}) {
        test("a narrow road below a very long curve", flat, [&](float y) { return isBetween(y, at - 4, at + 4) ? -10.0f : NOTHING; }, 250,
             {{-1100, 0, true, "a bridge, although hardly anything is below it"}, {500, 0, false, "and no other curve is one"}});
    }
    // The road ends on a cliff and goes on far below, on short curves and on long ones.
    for (const int metres : {10, 20, 50}) {
        test("a jump from a cliff", [](float y) { return y < 0 ? 20.0f : 0.0f; }, nothing, metres,
             {{-500, 20, false, "up on the cliff"}, {400, 0, false, "down on the road again, which is no bridge"}, {1500, 0, false, "and it stays there"}});
    }
    test("a gap over a valley", [](float y) { return isBetween(y, -520, -490) ? NOTHING : 0.0f; }, valley, 20,
         {{-560, 0, true, "on the bridge before the gap"}, {-430, 0, true, "and behind it still up there"}, {200, 0, false, "then on the road"}});
    test("a tunnel below other ground", flat, [](float y) { return isBetween(y, -600, -400) ? 15.0f : NOTHING; }, 20, {{-500, 0, false, "in the tunnel"}, {0, 0, false, "and behind it"}});
    test("a road without any ground", nothing, nothing, 20, {{-500, 0, false, "is at height 0"}});
    return finishTest("road_height_test");
}
