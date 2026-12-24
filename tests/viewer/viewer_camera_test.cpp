// The viewer's cameras: which way they go, and how fast.
#include "viewer/viewer_camera.hpp"

#include <cmath>

#include "../check_test.hpp"

namespace {

constexpr float QUARTER = 1.57079633f;

bool isNear(double a, double b, double tolerance = 0.01) { return std::abs(a - b) <= tolerance; }
bool isAt(const Vec3d& p, double x, double y, double z) { return isNear(p.x, x) && isNear(p.y, y) && isNear(p.z, z); }

void testFlying() {
    FlyCamera camera;
    camera.speed = 1;  // 10 m/s
    camera.update(1, {.ahead = 1});
    expect(isAt(camera.eye, 10, 0, 0), "heading 0 flies along x");
    camera.update(1, {.across = 1});
    expect(isAt(camera.eye, 10, -10, 0), "its right is -y");
    camera.heading = QUARTER;
    camera.update(1, {.across = 1});
    expect(isAt(camera.eye, 20, -10, 0), "a quarter to the left its right is x");
    camera.update(0.5f, {.up = 1, .is_fast = true});
    expect(isAt(camera.eye, 20, -10, 20), "up, four times as fast");
    camera.eye = {};
    camera.update(1, {.across = 1, .ahead = 1});
    expect(isNear(std::hypot(camera.eye.x, camera.eye.y), 10), "two keys at once aren't faster");
    camera.eye = {};
    camera.update(1, {.ahead = 0.5f});
    expect(isNear(camera.eye.y, 5), "half a stick is half as fast");
    camera.turnBy(0, 100);
    const Camera look = camera.look();
    expect(look.forward.z > 0.99f && look.forward.z < 1 && std::isfinite(look.forward.x), "it can't look over its own head");
    camera.eye = {};
    camera.update(1, {.ahead = 1});
    expect(isNear(camera.eye.z, 10, 0.1), "it flies where it looks");
    camera.changeSpeed(-100);
    expect(camera.speed == 0, "there is a slowest speed");
    camera.changeSpeed(100);
    expect(camera.speed == FlyCamera::SPEED_COUNT - 1, "and a fastest");
}

void testTurningAround() {
    Model model;
    model.lowest = {-1, -2, 0};
    model.highest = {1, 2, 4};
    OrbitCamera camera;
    const float before = camera.heading;
    camera.update(1, {}, false);
    expect(camera.heading != before, "a model turns by itself");
    camera.update(0.1f, {.across = 1}, false);
    const float turned = camera.heading;
    camera.update(1, {}, false);
    expect(camera.heading == turned, "until somebody turns it");

    const auto offCentre = [&] {
        const Camera look = camera.look(model);
        const double x = -look.eye.x, y = -look.eye.y, z = 2 - look.eye.z;
        const double along = x * look.forward.x + y * look.forward.y + z * look.forward.z;
        return std::sqrt(std::max(x * x + y * y + z * z - along * along, 0.0));
    };
    const auto distance = [&] {
        const Camera look = camera.look(model);
        return std::hypot(look.eye.x, look.eye.y, look.eye.z - 2);
    };
    expect(offCentre() < 0.01, "it looks at the middle of the model");
    const double far_away = distance();
    camera.zoomBy(5);
    expect(distance() < far_away * 0.6, "zooming goes nearer");
    camera.zoomBy(1000);
    expect(distance() > 0.01, "but not into it");
    camera = OrbitCamera();
    camera.moveBy(0.25f, 0);
    // The model is a quarter of the view's height to the right, so the camera went to the left.
    const Camera look = camera.look(model);
    const double right = look.eye.x * -std::sin(camera.heading) + look.eye.y * std::cos(camera.heading);
    expect(isNear(-right, 0.25 * 2 * std::tan(15 / 57.29578) * modelSize(model) * 2.2, 0.02), "a moved model follows the hand");
    Model nothing;
    expect(std::isfinite(OrbitCamera().look(nothing).eye.x) && OrbitCamera().look(nothing).near_limit > 0, "a model without a size is no problem");
}

// Two cells, each a square of 40 m: a slope, and a roof above flat ground.
WorldMap smallWorld() {
    WorldMap world;
    world.width = 2;
    world.cell_size = 40 * GROUND_UNITS_PER_METRE;
    world.cells.resize(4);
    const auto square = [](WorldCell& cell, float x, float y, float left_height, float right_height) {
        cell.exists = true;
        cell.middle = {x, y, 0};
        const auto first = static_cast<std::uint32_t>(cell.mesh.vertices.size());
        for (const auto& [corner_x, corner_y] : {std::pair{-20.0f, -20.0f}, {20.0f, -20.0f}, {20.0f, 20.0f}, {-20.0f, 20.0f}}) {
            cell.mesh.vertices.push_back({{corner_x, corner_y, corner_x < 0 ? left_height : right_height}, {}, 0, 0});
        }
        for (const std::uint32_t corner : {0u, 1u, 2u, 0u, 2u, 3u}) {
            cell.mesh.indices.push_back(first + corner);
        }
    };
    square(world.cells[0], -20, -20, 0, 40);
    square(world.cells[3], 20, 20, 1, 1);
    square(world.cells[3], 20, 20, 9, 9);
    return world;
}

void testGround() {
    const WorldMap world = smallWorld();
    expect(isNear(groundHeight(world, -20, -25).value_or(-1), 20) && isNear(groundHeight(world, -30, -25).value_or(-1), 10), "a slope");
    expect(isNear(groundHeight(world, 20, 25).value_or(-1), 9), "the highest one counts");
    expect(!groundHeight(world, -20, 20) && !groundHeight(world, 500, 0), "nothing where nothing is");
    FlyCamera camera;
    camera.goTo(world, {-20, -20, 0});
    expect(camera.eye.x < -20 && isNear(camera.eye.y, -20) && isNear(camera.eye.z, 24) && camera.look().forward.x > 0.9f, "a track's start is seen from behind");
    camera.goTo(world, {-20, -20, 2 * QUARTER});
    expect(camera.eye.x > -20 && camera.eye.z > 33, "never from below the ground");
}

}  // namespace

int main() {
    testFlying();
    testTurningAround();
    testGround();
    return finishTest("viewer_camera_test");
}
