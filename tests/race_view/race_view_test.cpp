// The parts of the view that need no ROM: pictures between two steps, cuts, any frame rate, split screen,
// skid marks and the original's bugs.
#include "race_view/race_view.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "../check_test.hpp"
#include "../game/made_up_world.hpp"
#include "assets/asset_names.hpp"
#include "game/core/angles.hpp"
#include "race_view/daylight.hpp"
#include "race_view/emitters.hpp"
#include "race_view/object_lights.hpp"
#include "race_view/running_lights.hpp"
#include "race_view/weather_show.hpp"

namespace {

constexpr RiderId RIDER = {0, 1};
constexpr RiderId OTHER = {1, 1};
constexpr float STEP_SECONDS = 1.0f / 25;

bool isNear(float a, float b, float tolerance = 1e-3f) { return std::fabs(a - b) <= tolerance; }

// Rides along x.
RiderSight riding(float x, float speed = 30) {
    RiderSight sight;
    sight.bike_place = {x, 0, 0.1f};
    sight.bike_middle = {x + 0.7f, 0, 0.6f};
    sight.rider_place = sight.body_place = {x + 0.6f, 0, 1};
    sight.velocity = {speed, 0, 0};
    sight.speed = sight.bike.speed = sight.rider.speed = speed;
    sight.rear.place = {x, 0, 0};
    sight.front.place = {x + 1.4f, 0, 0};
    return sight;
}

struct Stage {
    Assets assets;
    UploadedAssets uploaded;
    WorldMap map;
    SurfaceTunings surfaces;
    RaceShow show{assets, uploaded};
    OriginalBugs bugs = OriginalBugs::defaults(BugScope::LOOK_ONLY);
    float seconds = 0;

    void step(const RiderSight& now, RaceView& view, float step_seconds = STEP_SECONDS) {
        seconds += step_seconds;
        updateShownRider(show.riders, RIDER, {}, {}, now, step_seconds);
        show.stepMarks();
        view.step(show, seconds, {map, surfaces}, bugs, step_seconds);
    }
};

void testBetweenSteps() {
    Stage stage;
    RaceView view(RIDER);
    for (int i = 0; i < 120; i++) {
        stage.step(riding(static_cast<float>(i) * 0.5f), view);
    }
    const CameraPlace first = view.place(0), middle = view.place(0.5f), last = view.place(1);
    expect(isNear(last.eye.x - first.eye.x, 0.5f, 0.01f) && isNear(middle.eye.x - first.eye.x, 0.25f, 0.01f), "the camera moves evenly between two steps");
    const RiderSight between = sightBetween(stage.show.riders[0], 0.5f);
    expect(isNear(between.bike_middle.x - between.bike_place.x, 0.7f), "the bike's middle stays in the middle of the bike that is shown");
    expect(isNear(between.bike_place.x, 59.25f), "and so does the bike");
    expect(last.eye.x < 59.5f && last.target.x > 60, "it is behind him and looks ahead");

    stage.step(riding(500), view);
    expect(view.place(0).eye.x > 400 && sightBetween(stage.show.riders[0], 0).bike_place.x == 500, "whoever is put elsewhere is there at once, with his camera");
    expect(isNear(view.place(1).eye.y, 0, 0.01f) && view.place(1).eye.x < 500, "which is behind him");
}

void testFrameRate() {
    // Turns the corner at the same speed, whether there are 30, 60 or 144 steps in a second.
    float headings[3];
    int i = 0;
    for (const int rate : {30, 60, 144}) {
        Stage stage;
        RaceView view(RIDER);
        stage.step(riding(0), view, 1.0f / static_cast<float>(rate));
        RiderSight turned = riding(0);
        turned.velocity = {0, 30, 0};
        for (int frame = 0; frame < rate / 3 - rate / 3 % 2; frame++) {
            stage.step(turned, view, 1.0f / static_cast<float>(rate));
        }
        const Vec3f ahead = view.camera.look_direction;
        headings[i++] = std::atan2(ahead.y, ahead.x);
    }
    std::printf("      after 1/3 second: %.3f %.3f %.3f radians\n", headings[0], headings[1], headings[2]);
    expect(headings[0] > 0.8f && headings[0] < 1.3f && isNear(headings[0], headings[1], 0.01f) && isNear(headings[0], headings[2], 0.02f),
           "the camera follows as fast at any frame rate");
}

void testModes() {
    Stage stage;
    RaceView view(RIDER);
    updateShownRider(stage.show.riders, OTHER, {}, {}, riding(100), STEP_SECONDS);
    stage.step(riding(0), view);
    RiderSight fallen = riding(0.5f);
    fallen.rider.is_tumbling = true;
    fallen.body_place = {0, 5, 1};
    stage.step(fallen, view);
    const CameraMode mode = view.camera.mode;
    expect(mode == CameraMode::RIDER_TO_BIKE || mode == CameraMode::BIKE_TO_RIDER || mode == CameraMode::ORBIT_SLOW, "a fall has a camera of its own");
    stage.step(riding(0.6f), view);
    expect(view.camera.mode == CameraMode::FOLLOW, "back on the bike it follows again");
    RiderSight finished = riding(1);
    finished.is_finished = true;
    stage.step(finished, view);
    expect(view.camera.mode == CameraMode::POINT, "after the finish it looks at the others");
    view.is_race_over = true;
    stage.step(finished, view);
    expect(view.camera.mode == CameraMode::ORBIT, "then it goes round him");
    finished.is_out = true;
    stage.step(finished, view);
    expect(view.camera.mode == CameraMode::ORBIT, "who has just been busted still sees himself");
    finished.has_left = true;
    stage.step(finished, view);
    expect(view.camera.mode == CameraMode::ORBIT_FAST && view.place(0).eye.x > 80, "who is out watches somebody else");
}

void testButtons() {
    RaceCamera camera;
    for (int i = 0; i < 20; i++) {
        tiltCamera(camera, 1);
        zoomCamera(camera, -1);
    }
    expect(isNear(camera.pitch, 0.64f) && isNear(camera.zoom, 0.5f), "the player's buttons stop at the original's limits");
    OriginalBugs bugs = OriginalBugs::defaults(BugScope::LOOK_ONLY);
    RaceCamera with = camera, without = camera;
    RR_cameraResetZoom(with, bugs);
    bugs.set(OriginalBug::CAMERA_RESET_KEEPS_TILT, false);
    RR_cameraResetZoom(without, bugs);
    expect(with.pitch_change > 0.3f && without.pitch_change == 0 && with.zoom == 1, "a reset leaves it tilted, or not without the bug");
}

// --- Looking round ---

// Flat land with a wall of rock to the left of the road's middle, and a roof over the road.
constexpr float EVERYWHERE = -1e6f;
struct Rock {
    float height = 20;
    float distance = 3;
    float from_y = EVERYWHERE;  // where it begins, at the border of a cell
};
WorldMap makeGorge(bool has_wall, bool has_roof, const Rock& rock = {}) {
    WorldMap map = made_up::makeMap();
    for (WorldCell& cell : map.cells) {
        if (!cell.exists) {
            continue;
        }
        if (has_wall) {
            cell.ground_corners.clear();
            cell.ground_triangles.clear();
            cell.ground_groups.clear();
        }
        const auto first = static_cast<std::uint32_t>(cell.ground_triangles.size());
        const auto add_slab = [&](float left, float right, float z) {
            const auto corner = static_cast<std::uint32_t>(cell.ground_corners.size());
            const float height = std::trunc(z * 8);
            for (const auto& [x, y] : {std::pair<float, float>{left, -256}, {left, 256}, {right, 256}, {right, -256}}) {
                cell.ground_corners.push_back({x, y, height, {128, 128, 128}});
            }
            cell.ground_triangles.push_back({corner, corner + 1, corner + 2});
            cell.ground_triangles.push_back({corner, corner + 2, corner + 3});
        };
        if (has_wall) {
            const auto edge = static_cast<std::int16_t>(-rock.distance * GROUND_UNITS_PER_METRE);
            add_slab(-256, edge, cell.middle.y > rock.from_y ? rock.height : 0);
            add_slab(edge, 256, 0);
        }
        if (has_roof) {
            add_slab(-256, 256, 4);
        }
        const auto count = static_cast<std::uint32_t>(cell.ground_triangles.size()) - first;
        if (count > 0) {
            cell.ground_groups.push_back({Surface::GRASS, first, count});
        }
        for (CellSquare& square : cell.squares) {
            square.ground.count = static_cast<std::uint32_t>(cell.ground_groups.size());
        }
    }
    return map;
}

// Behind a bike that rides to the north, on the flat.
constexpr float LOOK_Y = 500;
const CameraPlace USUAL = {{made_up::ROAD_X, LOOK_Y - 6, 2.4f}, {made_up::ROAD_X, LOOK_Y + 5.8f, 0.6f}, {0, 0, 1}, {made_up::ROAD_X, LOOK_Y, 0.6f}};

struct Looking {
    WorldMap map;
    SurfaceTunings surfaces{};
    FreeLook look{};

    CameraPlace push(const StickPush& stick, float seconds, bool is_riding = true, float picture = 1.0f / 60) {
        for (float time = 0; time < seconds - picture / 2; time += picture) {
            look.turn(stick, usual, {map, surfaces}, picture, is_riding);
        }
        return look.placeFor(usual);
    }
    void move(const Vec3f& by) {
        for (Vec3f* const place : {&usual.eye, &usual.target, &usual.middle}) {
            *place = RR_vec3Add(*place, by);
        }
    }
    CameraPlace usual = USUAL;
};
bool isSamePlace(const CameraPlace& a, const CameraPlace& b, float most = 0) {
    return RR_vec3Distance(a.eye, b.eye) <= most && RR_vec3Distance(a.target, b.target) <= most && RR_vec3Distance(a.up, b.up) <= most;
}

void testLookRound() {
    constexpr StickPush NOTHING = {.is_on = true}, RIGHT = {.is_on = true, .turn = 1}, UP = {.is_on = true, .raise = 1}, DOWN = {.is_on = true, .raise = -1};
    constexpr float BEGINNING = 1.0f / 7;  // seconds that it loses until it moves as fast as the stick wants
    constexpr float QUARTER = PI / 2 / 3.2f + BEGINNING;
    constexpr float REST = 0.6f;  // until it stands still again
    const WorldMap flat = makeGorge(false, false);
    {
        Looking still{flat};
        expect(isSamePlace(still.push(NOTHING, 5), USUAL) && isSamePlace(still.push({.turn = 1, .raise = 1}, 1), USUAL), "without the stick, or with the setting off, the camera is the usual one in every bit");
    }
    {
        Looking right{flat};
        const CameraPlace place = right.push(RIGHT, QUARTER);
        const Vec3f sight = RR_vec3Sub(place.target, place.eye);
        std::printf("      a quarter to the right: eye %.1f %.1f %.1f, looks along %.1f %.1f\n", place.eye.x - USUAL.middle.x, place.eye.y - LOOK_Y, place.eye.z, sight.x, sight.y);
        expect(sight.x > 5 && std::fabs(sight.y) < 1.5f && place.eye.x < USUAL.middle.x - 5, "to the right it looks to the right, from the bike's left side");
        expect(isNear(RR_vec3Distance(place.eye, USUAL.middle), RR_vec3Distance(USUAL.eye, USUAL.middle), 0.02f), "as far away as before");
        bool is_there_all_round = true;
        for (int i = 0; i < 16; i++) {
            const CameraPlace next = right.push(RIGHT, PI / 4 / 3.2f);
            is_there_all_round = is_there_all_round && isNear(RR_vec3Distance(next.eye, USUAL.middle), RR_vec3Distance(USUAL.eye, USUAL.middle), 0.3f);
        }
        expect(is_there_all_round, "it can go round and round");
    }
    {
        Looking up{flat};
        const CameraPlace high = up.push(UP, 3);
        const float angle = std::atan2(high.eye.z - USUAL.middle.z, RR_vec2Distance(RR_vec3ToVec2(high.eye), RR_vec3ToVec2(USUAL.middle)));
        const CameraPlace low = up.push(DOWN, 3);
        std::printf("      up: %.2f radians, eye %.1f m high; down: eye %.2f m high\n", angle, high.eye.z, low.eye.z);
        expect(isNear(angle, 1.35f, 0.02f), "up it stops before it is right above the bike");
        expect(low.eye.z >= 0.39f && low.eye.z < 1, "down it stays above the ground");
    }
    {
        Looking back{flat};
        back.push(RIGHT, 0.5f);
        const CameraPlace turned = back.push(NOTHING, REST);
        expect(isSamePlace(back.push(NOTHING, 1.4f - REST), turned, 0.01f), "let go it stays for a while");
        const CameraPlace later = back.push(NOTHING, 0.4f);
        expect(!isSamePlace(later, turned, 1) && !isSamePlace(later, USUAL, 1), "then it goes back slowly");
        expect(isSamePlace(back.push(NOTHING, 4), USUAL), "to the usual place, in every bit");
        back.push(RIGHT, 0.5f);
        const CameraPlace standing = back.push(NOTHING, REST, false);
        expect(isSamePlace(back.push(NOTHING, 20, false), standing, 0.01f), "but it stays while the bike stands");
        expect(isSamePlace(back.push({.is_on = true, .goes_back = true}, 0.7f, false), USUAL), "the press brings it back at once");
        back.push(RIGHT, 0.5f);
        back.push({.is_on = true, .goes_back = true}, 1.0f / 60, false);
        expect(isSamePlace(back.push(NOTHING, 0.7f, false), USUAL), "also a short one, of a single picture");
        back.push(RIGHT, 0.5f);
        back.push({.is_on = true, .goes_back = true}, 1.0f / 60, false);
        back.push(RIGHT, 0.5f);
        const CameraPlace again = back.push(NOTHING, REST, false);
        expect(isSamePlace(back.push(NOTHING, 1, false), again, 0.01f) && !isSamePlace(again, USUAL, 1), "and who pushes the stick again looks round again");
        back.push(RIGHT, 0.5f);
        expect(isSamePlace(back.push({}, 0.01f), USUAL), "and so does the setting");
    }
    {
        // Softly: how fast it turns around the bike, picture by picture.
        constexpr float PICTURE = 1.0f / 60;
        Looking soft{flat};
        float angle = 0, speed = 0, sharpest = 0;
        const auto look = [&](const StickPush& stick, float seconds) {
            std::vector<float> speeds;
            for (float time = 0; time < seconds - PICTURE / 2; time += PICTURE) {
                const Vec3f arm = RR_vec3Sub(soft.push(stick, PICTURE).eye, USUAL.middle);
                const float next = std::atan2(-arm.x, -arm.y);  // 0 behind the bike
                speeds.push_back(RR_angleWrap(next - angle) / PICTURE);
                sharpest = std::max(sharpest, std::fabs(speeds.back() - speed));
                speed = speeds.back();
                angle = next;
            }
            return speeds;
        };
        const std::vector<float> begins = look(RIGHT, 0.6f);
        const float let_go_at = angle;
        const std::vector<float> rests = look(NOTHING, REST);
        const float glide = angle - let_go_at, there = angle;
        look(NOTHING, 1);
        float beyond = 0;
        for (int i = 0; i < 180; i++) {
            look(NOTHING, PICTURE);
            beyond = std::min(beyond, angle);
        }
        std::printf("      soft: %.2f, %.2f, %.2f radians a second in pictures 1, 6 and 30; %.2f more once let go; at most %.2f from one picture to the next\n", begins[0],
                    begins[5], begins[29], glide, sharpest);
        expect(begins[0] < 0.4f && begins[5] > 1 && begins[5] < 2.4f && begins[29] > 3, "it begins to turn softly, but is as fast as the stick wants before long");
        expect(std::ranges::is_sorted(begins, std::less{}, [](float s) { return std::round(s * 100); }), "faster and faster");
        expect(glide > 0.05f && glide < 0.35f && std::fabs(rests.back()) < 0.02f, "let go it runs out a little, and soon stands");
        expect(there > 1 && angle == 0 && beyond > -0.001f, "and back it doesn't swing past the middle");
        expect(sharpest < 0.75f, "it never starts or stops with a jerk");
        for (const float picture : {1.0f / 20, 1.0f / 60, 1.0f / 200}) {
            // Up to the highest place and down to the lowest: it slows down before both.
            Looking ends{flat};
            float hardest = 0;
            for (const StickPush& stick : {UP, DOWN}) {
                const auto angleNow = [&] {
                    const Vec3f arm = RR_vec3Sub(ends.look.placeFor(USUAL).eye, USUAL.middle);
                    return std::atan2(arm.z, std::hypot(arm.x, arm.y));
                };
                float before = angleNow(), pace = 0;
                for (float time = 0; time < 2.5f; time += picture) {
                    ends.push(stick, picture, true, picture);
                    const float next = angleNow(), now = std::fabs(next - before) / picture;
                    hardest = std::max(hardest, now < 0.01f ? pace : 0);  // how fast it was in the picture before it stood
                    pace = now;
                    before = next;
                }
            }
            std::printf("      at %.0f pictures a second the highest and lowest places are reached at %.2f radians a second\n", 1 / picture, hardest);
            expect(hardest < 0.12f, "at the highest and the lowest place it comes to rest, too");
        }
        for (const float press : {0.05f, 0.1f}) {
            // The stick turns it one way, the press begins to bring it back, and then he wants to go on.
            Looking obeys{flat};
            obeys.push(RIGHT, 0.7f);
            obeys.push({.is_on = true, .goes_back = true}, press);
            const auto angleNow = [&] {
                const Vec3f arm = RR_vec3Sub(obeys.look.placeFor(USUAL).eye, USUAL.middle);
                return std::atan2(-arm.x, -arm.y);
            };
            const float from = angleNow();
            float least = from;
            for (int i = 0; i < 30; i++) {
                obeys.push(RIGHT, PICTURE);
                least = std::min(least, angleNow());
            }
            std::printf("      against the way back it runs on %.2f radians\n", from - least);
            expect(from - least < 0.2f && angleNow() > least + 0.2f, "the stick stops the way back soon");
        }
    }
    {
        // The same way at any frame rate.
        Looking slow{flat}, fast{flat};
        expect(isSamePlace(slow.push(RIGHT, 0.5f, true, 1.0f / 20), fast.push(RIGHT, 0.5f, true, 1.0f / 200), 0.1f), "as fast at 20 pictures a second as at 200");
    }
    {
        Looking wall{makeGorge(true, false)};
        CameraPlace place = wall.push(RIGHT, QUARTER);
        std::printf("      a wall 3 m to the left: eye %.1f m to the left, %.1f m high\n", USUAL.middle.x - place.eye.x, place.eye.z);
        expect(place.eye.x > USUAL.middle.x - 3 && place.eye.z < 5, "it stays before a wall, not in or on it");
        Looking roof{makeGorge(false, true)};
        place = roof.push(UP, 3);
        std::printf("      a roof 4 m up: eye %.1f m high\n", place.eye.z);
        expect(place.eye.z < 4 && place.eye.z > 1, "and below the roof of a tunnel");

        Looking close{makeGorge(true, false, {.distance = 0.75f})};
        place = close.push(RIGHT, QUARTER);
        std::printf("      a wall 0.75 m to the left: eye %.2f m to the left, %.1f m high\n", USUAL.middle.x - place.eye.x, place.eye.z);
        expect(place.eye.x > USUAL.middle.x - 0.75f && place.eye.z > 2 && place.eye.z < 5, "with no room beside the bike it looks down from above");
        Looking closest{makeGorge(true, true, {.distance = 0.75f})};
        place = closest.push(RIGHT, QUARTER);
        expect(place.eye.x > USUAL.middle.x - 0.75f && place.eye.z > 1 && place.eye.z < 4, "but not through a tunnel's roof");

        Looking sunk{flat};
        sunk.move({0, 0, -1.6f});
        place = sunk.push(RIGHT, QUARTER);
        expect(place.eye.z > 0.09f && RR_vec3Distance(place.eye, sunk.usual.middle) > 4, "who lies in the ground looks from above it, and from as far away as ever");
    }
    for (const WallKind kind : {WallKind::SHEET, WallKind::BOX, WallKind::TRIANGLE}) {
        // A house's wall 3 m to the left, with flat ground on both sides of it.
        WorldMap street = makeGorge(false, false);
        for (WorldCell& cell : street.cells) {
            if (cell.exists) {
                const float x = made_up::ROAD_X - 3;
                Wall wall = {.kind = kind, .a = {x, LOOK_Y - 40, 0}, .b = {x, LOOK_Y + 40, 0}, .c = {x, LOOK_Y, 40}};
                wall.height = kind == WallKind::TRIANGLE ? 0 : 8;
                cell.wall_numbers = {static_cast<std::uint32_t>(cell.walls.size())};
                cell.walls.push_back(wall);
                for (CellSquare& square : cell.squares) {
                    square.walls = {0, 1};
                }
            }
        }
        Looking beside{street};
        beside.push(RIGHT, QUARTER);
        const CameraPlace place = beside.push(NOTHING, REST, false);
        const CameraPlace still = beside.push(NOTHING, 1, false);
        const float out = USUAL.middle.x - place.eye.x;
        std::printf("      the wall of a house 3 m to the left: eye %.2f m to the left, moves %.4f m in a second there\n", out, RR_vec3Distance(place.eye, still.eye));
        expect(out < 2.9f && out > 2 && isSamePlace(place, still, 0.01f), "it stays before the wall of a house too, and doesn't move there");
        const CameraPlace high = beside.push(UP, 3, false);
        expect(high.eye.z > 6, "and above it there is room");
        Looking other{street};
        expect(other.push({.is_on = true, .turn = -1}, QUARTER).eye.x > USUAL.middle.x + 5, "as on the other side");
    }
    for (const int turn : {0, 1, 2, 3}) {
        // A thick house 3 m to the left, that turns its front, an end, its back and the other end to him.
        constexpr float NEAR = 3, SIZE = 20;
        const auto corner = [&](float x, float y) {  // from the house's middle, turned with it
            const Vec3f place = RR_vec3RotateAxis({x, y, 0}, {0, 0, 1}, static_cast<float>(turn) * PI / 2);
            return Vec3f{made_up::ROAD_X - NEAR - SIZE / 2 + place.x, LOOK_Y + place.y, 0};
        };
        Wall house = {.kind = WallKind::BOX, .a = corner(SIZE / 2, -SIZE / 2), .b = corner(SIZE / 2, SIZE / 2), .c = {}};
        house.height = 8;
        house.thickness = SIZE;
        WorldMap street = makeGorge(false, false);
        for (WorldCell& cell : street.cells) {
            if (cell.exists) {
                cell.wall_numbers = {0};
                cell.walls = {house};
                for (CellSquare& square : cell.squares) {
                    square.walls = {0, 1};
                }
            }
        }
        Looking beside{street};
        const float out = USUAL.middle.x - beside.push(RIGHT, QUARTER).eye.x;
        std::printf("      a house 3 m to the left, side %d: eye %.1f m to the left\n", turn, out);
        expect(out < 2.9f && out > 2, "all four sides of a house stop it");
        Looking inside{street};
        inside.move({-NEAR - SIZE / 2, 0, 0});
        expect(inside.usual.middle.x - inside.push(RIGHT, QUARTER).eye.x > 5, "who is inside sees as far as ever");
    }
    for (const float height : {2.5f, 20.0f}) {
        // A wall that begins beside the road, past which he rides at 180 km/h, looking from that side.
        constexpr float PICTURE = 1.0f / 60, SPEED = 50;
        const float border = made_up::CELL_METRES * std::ceil(LOOK_Y / made_up::CELL_METRES);
        Looking ride{makeGorge(true, false, {.height = height, .from_y = border})};
        CameraPlace last = ride.push(RIGHT, QUARTER);
        float farthest = 0, in_rock = 0;
        bool was_beside = false;
        for (int i = 0; i < 400; i++) {
            ride.move({0, SPEED * PICTURE, 0});
            const CameraPlace next = ride.push(NOTHING, PICTURE, false);
            farthest = std::max(farthest, RR_vec3Distance(RR_vec3Sub(next.eye, ride.usual.middle), RR_vec3Sub(last.eye, RR_vec3Sub(ride.usual.middle, {0, SPEED * PICTURE, 0}))));
            GroundPoint below;
            below.x = next.eye.x * GROUND_UNITS_PER_METRE;
            below.y = next.eye.y * GROUND_UNITS_PER_METRE;
            below.z = next.eye.z * GROUND_UNITS_PER_METRE;
            const float ground = RR_objUpdateGround({ride.map, ride.surfaces}, below) ? below.z / GROUND_UNITS_PER_METRE : 0;
            was_beside = was_beside || ground > 1 || RR_vec3Distance(next.eye, ride.usual.middle) < 4;
            in_rock += ground > next.eye.z ? PICTURE : 0;
            last = next;
        }
        std::printf("      past the end of a wall %.1f m high: at most %.2f m from picture to picture, %.2f s in the rock\n", height, farthest, in_rock);
        expect(was_beside && farthest < 1 && in_rock < 0.2f, "where a wall begins, the camera moves out of its way quickly, without a jump");
    }
    {
        // Slopes to the left, each a little steeper than the last one: no steepness at which the eye suddenly is somewhere else.
        WorldMap slope = makeGorge(true, false, {.height = 0, .distance = 0.5f});
        const auto eye_at = [&](float rise) {
            for (WorldCell& cell : slope.cells) {
                for (std::size_t i = 0; cell.exists && i < 2 && i < cell.ground_corners.size(); i++) {  // the slab's far edge
                    cell.ground_corners[i].z = std::trunc(rise * 63.5f * 8);
                }
            }
            Looking beside{slope};
            return beside.push(RIGHT, QUARTER).eye;
        };
        Vec3f last = eye_at(0);
        float farthest = 0;
        for (int i = 1; i <= 100; i++) {
            const Vec3f eye = eye_at(static_cast<float>(i) * 0.02f);
            farthest = std::max(farthest, RR_vec3Distance(eye, last));
            last = eye;
        }
        std::printf("      on slopes up to 63 degrees: at most %.2f m from one to the next, at last %.1f m to the left, %.1f m high\n", farthest, USUAL.middle.x - last.x, last.z);
        expect(farthest < 0.6f && last.x < USUAL.middle.x - 0.3f, "and the steeper a slope is, the nearer it comes, bit by bit");
    }
    {
        // On the way back nothing jumps, not even where the usual place takes over.
        Looking smooth{flat};
        CameraPlace last = smooth.push({.is_on = true, .turn = 1, .raise = 1}, 0.6f);
        float farthest = 0;
        for (int i = 0; i < 400; i++) {
            const CameraPlace next = smooth.push(NOTHING, 1.0f / 60);
            farthest = std::max(farthest, RR_vec3Distance(next.eye, last.eye));
            last = next;
        }
        std::printf("      the way back: at most %.2f m from picture to picture\n", farthest);
        expect(farthest < 0.7f && isSamePlace(last, USUAL), "and it goes back without a jump");
    }
}

void testSplitScreen() {
    const std::vector<ScreenPart> two = splitScreen(2), three = splitScreen(3);
    expect(splitScreen(1).size() == 1 && two.size() == 2 && three.size() == 4 && splitScreen(4).size() == 4, "1, 2 or 4 views");
    expect(two[1].top == 0.5f && two[1].left == 0 && two[1].right == 1 && three[3].left == 0.5f && three[3].top == 0.5f, "one above the other, or in the corners");

    Stage stage;
    std::vector<RaceView> views;
    for (const ScreenPart& part : splitScreen(4)) {
        views.emplace_back(RiderId{static_cast<std::uint32_t>(part.number), 1}, part);
        RiderSight sight = riding(static_cast<float>(part.number) * 50);
        const float heading = static_cast<float>(part.number) * 0.5f;
        sight.velocity = {30 * std::cos(heading), 30 * std::sin(heading), 0};
        sight.bike_euler.z = heading;
        updateShownRider(stage.show.riders, views.back().rider, {}, {}, sight, STEP_SECONDS);
    }
    for (RaceView& view : views) {
        view.step(stage.show, 1, {stage.map, stage.surfaces}, stage.bugs, STEP_SECONDS);
    }
    const Scene around;
    const auto headingOf = [&](int view) { return views[static_cast<std::size_t>(view)].toView(around).sky->heading; };
    RaceLook look;
    stage.show.draw(1, 0, look, views);
    expect(headingOf(1) > headingOf(0) + 10 && headingOf(3) > headingOf(2) + 10, "everybody has their own sky by default");
    look.bugs.set(OriginalBug::SHARED_SKY_IN_SPLIT_SCREEN, true);
    stage.show.draw(1, 0, look, views);
    expect(headingOf(1) == headingOf(0) && headingOf(2) == headingOf(3) && headingOf(2) > headingOf(0) + 10, "each row shares a sky");
}

void testMarks() {
    // 20 m at any frame rate.
    std::size_t counts[3];
    bool are_even = true;
    int i = 0;
    for (const int rate : {30, 60, 144}) {
        Stage stage;
        RaceView view(RIDER);
        for (int frame = 0; frame <= rate; frame++) {
            RiderSight sight = riding(20.0f * static_cast<float>(frame) / static_cast<float>(rate), 20);
            sight.rear.leaves_mark = frame > 0;
            stage.step(sight, view, 1.0f / static_cast<float>(rate));
        }
        const std::deque<SkidMark>& marks = stage.show.marks().all();
        for (std::size_t mark = 1; mark < marks.size(); mark++) {
            are_even = are_even && isNear(marks[mark].place.x - marks[mark - 1].place.x, 0.72f);
        }
        counts[i++] = marks.size();
    }
    std::printf("      %zu %zu %zu marks\n", counts[0], counts[1], counts[2]);
    expect(counts[0] == 28 && counts[1] == 28 && counts[2] == 28 && are_even, "skid marks have the same distance at any frame rate");
}

// Marks that a mod wants: of wheels that don't slide, and at a place.
void testMarksOfMods() {
    ShownRider rider;
    rider.id = RIDER;
    SkidMarks marks;
    Cues cues;
    const auto ride = [&](bool is_down) {
        for (int i = 0; i < 25; i++) {
            const float x = rider.now.rear.place.x + 0.8f;
            rider.before = rider.now;
            rider.now = riding(x, 20);
            rider.now.rear.is_down = rider.now.front.is_down = is_down;
            marks.step(std::span(&rider, 1), {}, cues);
        }
        return marks.all().size();
    };
    expect(ride(true) == 0, "wheels that hold leave no marks");
    const std::uint32_t number = addCue(cues, {.kind = CueKind::TIRE_MARK, .what = {}, .rider = RIDER, .on_front = false, .lasts = true}, 0);
    expect(ride(false) == 0, "nor do those in the air, though a mod wants it");
    const std::size_t count = ride(true);
    std::printf("      %zu marks on 20 m\n", count);
    expect(count >= 27 && count <= 29 && std::ranges::all_of(marks.all(), &SkidMark::is_rear), "on the ground the rear wheel leaves them, as the mod wants");
    marks.takeBack();
    marks.step(std::span(&rider, 1), {}, cues);
    expect(marks.all().size() == count, "the same if the step is done again");
    stopCue(cues, number, 0);
    expect(ride(true) == count, "until the mod stops it");

    const WorldMap map = made_up::makeMap();
    const SurfaceTunings surfaces;
    const Ground ground = {map, surfaces};
    addCue(cues, {.kind = CueKind::TIRE_MARK, .what = {}, .has_place = true, .place = {made_up::ROAD_X, 5, 0}, .size = 2, .heading = 1, .on_rear = false}, 0);
    marks.addPlaced(cues, ground);
    marks.addPlaced(cues, ground);
    expect(marks.placed().size() == 1 && marks.placed()[0].size == 2 && !marks.placed()[0].is_rear, "one at a place comes once");
    marks.takeBack();
    expect(marks.placed().size() == 1, "and stays if a step is done again");
}

// A free car rolls over, and slides sideways.
void testFreeCars() {
    World world;
    world.rules.steps_per_second = 25;
    const VehicleId id = world.vehicles.add({});
    Vehicle& car = *world.vehicles.find(id);
    car.is_free = true;
    car.wheelbase = 3;
    std::vector<ShownVehicle> shown;
    updateShownVehicles(shown, world);
    expect(!shown[0].brakes, "a free one that stands without a foot on the brake shows no brake lights");
    car.body.quat = RR_eulerToQuat({2, 0, 0});  // on its side, on its way to the roof
    car.body.pos = {1, 0, 2};
    car.state.motion.controls.brake = 0.5f;
    updateShownVehicles(shown, world);
    const ThingPlace half = shown[0].placeAt(0.5f);
    const Vec3f up = RR_quatRotate(half.rotation, {0, 0, 1});
    expect(isNear(up.z, std::cos(1.0f)) && isNear(half.place.z, 1) && shown[0].brakes, "it turns over evenly between two steps, also in the air, and brakes");

    car.body.quat = {};
    car.body.pos = {};
    SkidMarks marks;
    const auto slide = [&](float speed, int steps) {
        car.body.vel = {0, speed, 0};
        car.state.motion.slide = speed;
        for (int i = 0; i < steps; i++) {
            car.body.pos.y += speed / 25;
            updateShownVehicles(shown, world);
            marks.step({}, shown);
        }
        return marks.all().size();
    };
    expect(slide(1, 20) == 0, "it rolls without a mark");
    const std::size_t count = slide(10, 25);
    std::printf("      %zu marks of 4 tires on 10 m\n", count);
    expect(count >= 4 * 13 && count <= 4 * 15, "each tire that slides leaves marks");
    marks.takeBack();
    marks.step({}, shown);
    expect(marks.all().size() == count, "the same if the step is done again");
}

void testSeats() {
    World world;
    world.rules.steps_per_second = 25;
    const ObjectId id = world.objects.add({});
    std::vector<RiderCorrection> corrections;
    for (int i = 0; i < 2; i++) {
        Rider rider;
        rider.is_active = true;
        rider.seat.object = id;
        corrections.push_back({.id = world.riders.add(rider), .bike_place = {2, 0, 0}});
    }
    std::vector<ShownObject> shown;
    updateShownObjects(shown, world, corrections);
    expect(isNear(shown[0].now.place.x, 2), "what two sit in is corrected once");

    Rider& rider = *world.riders.find(corrections[0].id);
    const auto followsNose = [&](const Vec3f& vel) {
        rider.machine.body.vel = vel;
        rider.machine.body.speed = RR_vec3Length(vel);
        return riderSightOf(world, rider).follows_nose;
    };
    rider.machine.body.axes = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    expect(followsNose({0.1f, -0.1f, 20}) && followsNose({-30, 1, 0}), "the camera stays behind what rises or flies backwards");
    expect(!followsNose({20, 20, 0}), "else it looks where that goes");
    const float usual = riderSightOf(world, rider).bike_middle.z;
    rider.seat.camera_height = 0;
    const float foot = riderSightOf(world, rider).bike_middle.z;
    rider.seat.camera_height = 2;
    expect(foot <= usual && isNear(riderSightOf(world, rider).bike_middle.z, foot + 2), "a height of 0 is a height as well");
}

// --- What needs models: a rider whose first bone turns with his lean, and a bike with two wheels ---

struct ModelStage : Stage {
    TextId bike = *TextId::parse("base:bike_test");

    ModelStage() {
        const auto addModel = [&](const TextId& id, int bones, bool has_wheels) {
            Model model;
            for (int level = 0; level < 3; level++) {
                DetailLevel& detail = model.levels.emplace_back();
                for (int bone = 0; bone < bones; bone++) {
                    detail.bones.push_back({bone == 0 ? Bone::NONE : 0, {static_cast<float>(bone), 0, 0}, {}, has_wheels && bone > 0});
                }
            }
            assets.models.add(id, model);
            uploaded.models.emplace(id, ModelId{static_cast<std::uint32_t>(uploaded.models.size()), 1});
        };
        addModel(baseId(MODEL_RIDER_SPORT_MAN), 2, false);
        addModel(*TextId::parse("base:model_bike_test"), 3, true);
        uploaded.skins.resize(1);
        Animation lean;
        lean.length = 1;
        lean.tracks.push_back({{{{0, 0, 0, 1}, 0}, {RR_eulerToQuat({1, 0, 0}), 1}}, {}});
        assets.animations.add(baseId(AssetKind::ANIM, ANIM_RIDER_SPORT_LEAN), lean);
    }
};

// The pose of the second bone of a rider's or a bike's model, as the scene shows it.
float bonePose(const RaceView& view, const TextId& model, const UploadedAssets& uploaded) {
    const Scene around;
    const Scene& scene = *view.toView(around).only_here;
    for (const Instance& instance : scene.instances) {
        if (instance.model == uploaded.model(model)) {
            const Quat& turn = scene.poses[instance.first_pose + 1].rotation;
            return 2 * std::atan2(model == baseId(MODEL_RIDER_SPORT_MAN) ? turn.x : turn.y, turn.w);
        }
    }
    return NAN;
}

// Rides near the camera leaning one way, far away the other way, then rolls on near the camera after the finish.
float poseAfterFinish(bool has_bug) {
    ModelStage stage;
    RaceShow show(stage.assets, stage.uploaded);
    RaceView view(RIDER);
    RaceLook look;
    look.bugs.set(OriginalBug::OLD_POSE_AFTER_FINISH, has_bug);
    const auto ride = [&](float x, float lean, bool is_finished) {
        RiderSight other = riding(x);
        other.rider.wanted_lean = lean;
        other.is_finished = is_finished;
        other.rider.finish_time = is_finished ? 1.0f : 0.0f;
        updateShownRider(show.riders, OTHER, {}, {}, other, STEP_SECONDS);
        updateShownRider(show.riders, RIDER, {}, {}, riding(0), STEP_SECONDS);
        view.step(show, 0, {stage.map, stage.surfaces}, look.bugs, STEP_SECONDS);
        show.draw(1, 0.5f, look, {&view, 1});
    };
    for (int i = 0; i < 20; i++) {
        ride(3, 0.4f, false);
    }
    for (int i = 0; i < 20; i++) {
        ride(100, -0.4f, false);
    }
    ride(100, 0, true);
    ride(3, 0, true);
    return bonePose(view, baseId(MODEL_RIDER_SPORT_MAN), stage.uploaded);
}

void testOldPose() {
    const float with = poseAfterFinish(true), without = poseAfterFinish(false);
    std::printf("      leans %.2f with the bug, %.2f without\n", with, without);
    expect(std::fabs(with) > 0.2f && isNear(with, -without, 0.01f), "after the finish he has the pose from when he was last as near, or his last one");
}

void testFastWheels() {
    float turned[2];
    for (const bool has_bug : {false, true}) {
        ModelStage stage;
        RaceShow show(stage.assets, stage.uploaded);
        RiderSight sight = riding(0);
        sight.bike.rear.turn_speed = sight.bike.front.turn_speed = 1;
        updateShownRider(show.riders, RIDER, stage.bike, {}, sight, STEP_SECONDS);
        std::vector<RaceView> views;
        for (const ScreenPart& part : splitScreen(2)) {
            views.emplace_back(RIDER, part);
        }
        RaceLook look;
        look.bugs.set(OriginalBug::FAST_WHEELS_IN_SPLIT_SCREEN, has_bug);
        show.draw(1, 0.1f, look, views);
        turned[has_bug ? 1 : 0] = bonePose(views[1], *TextId::parse("base:model_bike_test"), stage.uploaded);
    }
    expect(isNear(turned[0], 0.1f) && isNear(turned[1], 0.3f), "wheels turn three times as fast with two views, or not without the bug");
}

// Hats and plates: on what they are, with its light, not where nobody could see them, and nothing changes without them.
void testAttachments() {
    ModelStage stage;
    ExtraModels mod_models;
    const TextId hat_model = *TextId::parse("test:model_hat"), hat = *TextId::parse("test:hat"), sticker = *TextId::parse("test:sticker"), lost = *TextId::parse("test:lost");
    Model model;
    model.levels.push_back({{{}}, {}, {}, {}});
    model.lowest = {-0.1f, -0.1f, 0};
    model.highest = {0.1f, 0.1f, 0.2f};
    const ModelId hat_id = {77, 1};
    mod_models.models.emplace(hat_model, model);
    mod_models.uploaded.emplace(hat_model, hat_id);

    // The bike has the names of a real one, so that it has places: here only those that need no triangles.
    const TextId bike = *TextId::parse("base:bike_dumoto_500");
    Model wheels = *stage.assets.models.find(*TextId::parse("base:model_bike_test"));
    for (DetailLevel& level : wheels.levels) {
        level.vertices = {{{-0.3f, 0, 0}, {}, 0, 0}, {{0.3f, 0, 0}, {}, 0, 0}, {{0, 0, 0.6f}, {}, 0, 0}};
        level.indices = {0, 1, 2, 0, 1, 2};
        level.parts = {{1, {}, SkinPicture::NONE, 0, 3}, {2, {}, SkinPicture::NONE, 3, 3}};
    }
    stage.assets.models.add(baseId(MODEL_BIKE_DUMOTO_500), wheels);
    const ModelId bike_id = {50, 1};
    stage.uploaded.models.emplace(baseId(MODEL_BIKE_DUMOTO_500), bike_id);

    World world;
    world.content.attachments.kinds.add(hat, {.model = hat_model, .on = AttachTo::BIKE, .place = "rear_wheel", .position = {0, 0, 0.5f}, .scale = 2});
    world.content.attachments.kinds.add(sticker, {.model = hat_model, .on = AttachTo::BIKE, .place = "front_wheel"});
    world.content.attachments.kinds.add(lost, {.model = hat_model, .on = AttachTo::BIKE, .place = "nowhere"});
    const auto draw = [&](std::vector<TextId> worn, float x, float detail_distance, int players) {
        RaceShow show(stage.assets, stage.uploaded, &mod_models);
        show.step(world);  // tells it of the kinds
        RiderSight sight = riding(x);
        sight.bike_color = {10, 20, 30};
        updateShownRider(show.riders, RIDER, {}, {}, riding(0), STEP_SECONDS);
        updateShownRider(show.riders, OTHER, bike, {}, sight, STEP_SECONDS);
        show.riders.back().attachments = std::move(worn);
        RaceView view(RIDER, splitScreen(players)[0]);
        view.step(show, 0, {stage.map, stage.surfaces}, stage.bugs, STEP_SECONDS);
        RaceLook look;
        look.detail_distance = detail_distance;
        show.draw(1, 0, look, {&view, 1});
        const Scene around;
        return view.toView(around).only_here->instances;
    };
    const auto count = [&](const std::vector<Instance>& instances) { return std::ranges::count(instances, hat_id, &Instance::model); };
    const std::vector<Instance> without = draw({}, 5, 1, 1), with = draw({hat, sticker, lost}, 5, 1, 1);
    expect(count(without) == 0 && count(with) == 2 && with.size() == without.size() + 2, "what is worn is drawn, but for a place that isn't there");
    const auto worn_by = std::ranges::find(with, bike_id, &Instance::model);
    const auto worn = std::ranges::find(with, hat_id, &Instance::model);
    expect(worn != with.end() && worn_by != with.end() && worn->light.red == worn_by->light.red && worn->has_near_fog == worn_by->has_near_fog && worn->scale.x == 2 && worn->first_pose == Instance::AT_REST,
           "with the light and fog of what it is on");
    // The bones of the test's bike are 1 and 2 m ahead, and so are its wheels' middles; the hat is half a metre higher.
    expect(worn != with.end() && isNear(static_cast<float>(worn->position.x), 5 + 1, 0.01f) && isNear(static_cast<float>(worn->position.z), 0.1f + 0.3f + 0.5f, 0.01f), "at its place");
    expect(count(draw({hat, sticker}, 100, 1, 1)) == 2 && count(draw({hat, sticker}, 200, 1, 1)) == 1 && count(draw({hat, sticker}, 400, 1, 1)) == 0 &&
               count(draw({hat, sticker}, 400, 4, 1)) == 2, "small things go first with the distance, later with more detail");
    expect(count(draw({hat, sticker}, 40, 1, 1)) == 2 && count(draw({hat, sticker}, 100, 1, 4)) == 1, "and earlier in a split screen");
}

// Who is near is shown better, and in a crowd each keeps what is theirs while others come and go.
void testPeople() {
    ModelStage stage;
    stage.assets.models.add(baseId(MODEL_PEDESTRIAN), *stage.assets.models.find(baseId(MODEL_RIDER_SPORT_MAN)));
    const ModelId person_id = {60, 1};
    stage.uploaded.models.emplace(baseId(MODEL_PEDESTRIAN), person_id);
    stage.uploaded.skins.resize(static_cast<std::size_t>(FIRST_PERSON_SKIN) + 1);
    RaceShow show(stage.assets, stage.uploaded);
    RaceView view(RIDER);
    updateShownRider(show.riders, RIDER, {}, {}, riding(0), STEP_SECONDS);
    view.step(show, 0, {stage.map, stage.surfaces}, stage.bugs, STEP_SECONDS);
    const auto levelAt = [&](float x, float detail_distance) {
        ShownPerson person;
        person.skin = FIRST_PERSON_SKIN;
        person.now.place = person.before.place = {x, 0, 0};
        show.people = {person};
        RaceLook look;
        look.detail_distance = detail_distance;
        show.draw(1, 0, look, {&view, 1});
        const std::vector<Instance>& shown = view.toView(Scene{}).only_here->instances;
        const auto found = std::ranges::find(shown, person_id, &Instance::model);
        return found != shown.end() ? found->level : -1;
    };
    const float looked_at = view.place(1).target.x;
    expect(levelAt(looked_at + 29, 1) == 0 && levelAt(looked_at + 31, 1) == 1 && levelAt(looked_at + 31, 2) == 0,
           "somebody 30 m from the point looked at gets the simple model, later with more detail");

    World world;
    std::vector<PersonId> ids;
    for (int i = 0; i < 300; i++) {
        ids.push_back(world.people.add({}));
        world.people.find(ids.back())->body.pos.x = static_cast<float>(i);
    }
    std::vector<ShownPerson> people;
    updateShownPeople(people, world);
    for (int i = 0; i < 300; i += 3) {
        world.people.remove(ids[static_cast<std::size_t>(i)]);
    }
    for (const auto [id, person] : world.people) {
        person.body.pos.x += 0.25f;
    }
    const PersonId fresh = world.people.add({});
    updateShownPeople(people, world);
    const auto moves_on = [&](const ShownPerson& person) { return person.now.place.x - person.before.place.x == (person.id == fresh ? 0.0f : 0.25f); };
    expect(people.size() == 201 && std::ranges::all_of(people, moves_on), "each of a crowd goes on from their own place, and who takes a free slot starts there");
}

// Sparks and the like come from the events, only near a view, and move alike at any frame rate.
void testParticles() {
    const Stage stage;
    const Ground ground = {stage.map, stage.surfaces};
    const auto is_player = [](RiderId) { return true; };
    const Vec3f near_eye[] = {{0, -5, 1}}, far_eye[] = {{0, -500, 1}};
    RideEvent scrape;
    scrape.kind = RideEventKind::WALL_SPARKS;
    scrape.rider = RIDER;
    scrape.velocity = {20, 0, 0};
    scrape.normal = {0, 0, 1};

    Particles away;
    away.tell({&scrape, 1}, is_player, far_eye, stage.bugs, STEP_SECONDS);
    expect(away.all().empty(), "no sparks where nobody looks");

    std::vector<Vec3f> places;
    for (const int rate : {30, 60, 240}) {
        Particles particles;
        particles.tell({&scrape, 1}, is_player, near_eye, stage.bugs, STEP_SECONDS);
        expect(particles.all().size() == 4, "a player's bike scrapes off four sparks");
        for (int i = 0; i < rate / 5; i++) {
            particles.move(ground, 1.0f / static_cast<float>(rate));
        }
        places.push_back(particles.all().at(0).place);
    }
    expect(RR_vec3Distance(places[0], places[1]) < 0.05f && RR_vec3Distance(places[1], places[2]) < 0.05f, "they fly as far at any frame rate");

    // Across the way that they fly, all of them turn to one side with the original's bug.
    const auto spread = [&](const OriginalBugs& bugs) {
        Particles particles;
        for (int i = 0; i < 100; i++) {
            particles.tell({&scrape, 1}, is_player, near_eye, bugs, STEP_SECONDS);
        }
        // One that flies straight back counts as neither.
        return std::ranges::count_if(particles.all(), [](const Particle& particle) { return particle.velocity.y > 0; });
    };
    OriginalBugs without = stage.bugs;
    without.set(OriginalBug::SPARKS_TO_ONE_SIDE, false);
    const auto with_bug = spread(stage.bugs), spread_out = spread(without);
    std::printf("      %d of 400 sparks fly to the left, %d without the bug\n", static_cast<int>(with_bug), static_cast<int>(spread_out));
    expect(with_bug > 395 && spread_out > 150 && spread_out < 250, "sparks all fly to one side, or not without the bug");

    // Two players far apart, dust beside the first one.
    {
        Stage split;
        updateShownRider(split.show.riders, RIDER, {}, {}, riding(0), STEP_SECONDS);
        updateShownRider(split.show.riders, OTHER, {}, {}, riding(500), STEP_SECONDS);
        std::vector<RaceView> views;
        views.emplace_back(RIDER, splitScreen(2)[0]);
        views.emplace_back(OTHER, splitScreen(2)[1]);
        RaceLook look;
        for (RaceView& view : views) {
            view.step(split.show, STEP_SECONDS, {split.map, split.surfaces}, look.bugs, STEP_SECONDS);
        }
        split.show.draw(1, 0, look, views);  // now the cameras are in place
        split.show.tell({&scrape, 1}, views, look.bugs);
        split.show.draw(1, 0, look, views);
        const auto sprites = [&](std::size_t view) { return views[view].toView(Scene{}).only_here->sprites.size(); };
        expect(sprites(0) > 0 && sprites(1) > 0, "a crash far away is seen in the other view too");
    }

    // What comes out of a weapon holds still within one of the original's frames.
    const WeaponSpray zap = {WeaponSpray::Kind::ZAP, 0.4f, {0, 0.5f, 0}, {0, 1, 0}};
    const std::vector<Particle> now = weaponParticles(zap, {}, 0, 1.001), same = weaponParticles(zap, {}, 0, 1.02), later = weaponParticles(zap, {}, 0, 1.05);
    expect(now.size() == 3 && RR_vec3Distance(now[1].place, same[1].place) == 0 && RR_vec3Distance(now[1].place, later[1].place) > 0, "a tazer's sparks jump 30 times a second");
    expect(weaponParticles({}, {}, 0, 1).empty(), "and there are none without a blow");
}

// A lightning makes the ground as bright as by day for a moment. No lamp goes out for that.
void testLightning() {
    Sky night;
    night.sun_height = -24;
    night.weather.lightning = 1;
    WeatherShow show;
    show.begin(night);
    int flashes = 0, bright_ones = 0, changes = 0;
    for (double seconds = 0; seconds < 600; seconds += 0.02) {
        show.update(night, seconds, 0.02f);
        Scene scene;
        scene.sunlight = sunlightAt(night.sun_height);
        const float needed = darknessOf(scene.sunlight);
        show.addTo(scene);
        flashes += scene.weather.bolt > 0 ? 1 : 0;
        changes += std::abs(darknessOf(scene.sunlight) - needed) > 1e-3f ? 1 : 0;
        scene.sunlight.flash = {0, 0, 0, 1};
        scene.sunlight.lamps = 0;  // only the light counts here
        bright_ones += darknessOf(scene.sunlight) == 0 ? 1 : 0;
    }
    std::printf("      %d pictures with a flash, %d of them bright\n", flashes, bright_ones);
    expect(flashes > 0 && bright_ones > 0, "some flashes are as bright as the day");
    expect(changes == 0, "but the lamps stay as bright as they were");
    expect(darknessOf(sunlightAt(45)) == 0 && darknessOf(sunlightAt(10)) > 0.6f, "lamps are off by day, and on in the evening");
}

// A tower whose head, 10 metres up, turns once in 4 seconds. A light and some smoke are 2 metres ahead of its middle.
Model tower() {
    Model model;
    std::vector<Bone>& bones = model.levels.emplace_back().bones;
    bones.resize(2);
    bones[1].parent = 0;
    bones[1].position = {0, 0, 10};
    PartTurn turn;
    turn.bone = 1;
    turn.axis = {0, 0, 1};
    turn.speed = PI / 2;
    model.turns.push_back(turn);
    ObjectLight light;
    light.kind = LightKind::SPOT;
    light.position = {2, 0, 10};
    light.way = {1, 0, 0};
    light.bone = 1;
    model.lights.push_back(light);
    model.emitters.push_back({"smoke_particleEmitter", {2, 0, 10}, {1, 0, 0}, 1, R"({"effect":"sparks"})"});
    return model;
}

void testLightsOnParts() {
    const Model model = tower();
    PartClock clock;
    clock.advance(1, 0);  // a quarter of a turn
    const PartMove move = partNow(model, 1, clock);
    const Vec3f place = move.place({2, 0, 10});
    expect(isNear(place.x, 0) && isNear(std::abs(place.y), 2) && isNear(place.z, 10), "what is on a part goes round with it");
    const RunningLights lights(model.lights, model, ContentList<Texture>());
    const ObjectLight now = lights.at(0, &clock).front(), rest = lights.at(0).front();
    expect(isNear(now.position.y, place.y) && isNear(std::abs(now.way.y), 1) && isNear(now.way.x, 0), "so does a spotlight and where it shines");
    expect(rest.position.x == 2 && rest.way.x == 1, "which stays where it is without a clock");
}

// A spotlight shines on the ground below it from however high up: from a helicopter just as from a post.
void testSpotFromAbove() {
    const WorldMap map = made_up::makeMap();
    const SurfaceTunings surfaces;
    const Ground ground = {map, surfaces};
    ObjectLight spot;
    spot.kind = LightKind::SPOT;
    spot.way = {0, std::sqrt(0.5f), -std::sqrt(0.5f)};  // along the road
    spot.reach = 100;
    spot.angle = 10;
    LitThing flying = {{made_up::ROAD_X, 0, 20}, {}, -0.3f};
    const Light without = lightOf(spot, flying, 1, false);
    flying.ground = &ground;
    const Light with = lightOf(spot, flying, 1, false);
    expect(without.pool.ahead < 1, "without ground a spotlight's puddle is on a floor under its thing");
    expect(isNear(with.pool.height, 20, 0.05f) && isNear(with.pool.ahead, 20, 0.05f) && with.pool.strength > 0.1f, "with it, where the light meets the ground");
    spot.intensity = 3;
    const Light strong = lightOf(spot, flying, 1, false);
    expect(isNear(strong.brightness, 3 * with.brightness) && isNear(strong.beam, 3 * with.beam) && isNear(strong.pool.strength, 3 * with.pool.strength) && strong.glow == with.glow, "its intensity makes the light, the beam and the puddle brighter, not the glow");
    flying.place.z = 200;
    expect(lightOf(spot, flying, 1, false).pool.strength == 0, "from too high up nothing gets there");
}

void testEmitters() {
    float size = 1;
    std::string problem;
    ModelEmitter emitter = tower().emitters.front();
    const auto with = [&](const char* settings) {
        emitter.settings = settings;
        return effectOf(emitter, nullptr, size, problem);
    };
    const std::optional<EffectKind> smoke = with("null"), more = with(R"({"per_second":50,"size":2,"cycles":{"x":1}})");
    expect(smoke && smoke->per_second > 0, "an emitter smokes if it says nothing else");
    expect(more && more->per_second == 50 && more->size == 2 && more->end_size > 2, "one can change that, and what Blender adds doesn't matter");
    expect(with(R"({"effect":"sparks"})").has_value(), "the game's own sparks");
    expect(!with(R"({"effect":"nothing_like_it"})") && !problem.empty(), "an effect that isn't there");
    expect(!with(R"({"per_second":0})") && !with(R"({"per_second":"many"})") && !with(R"({"effect":5})"), "and other mistakes");

    Model model = tower();
    model.emitters.front().settings = R"({"per_second":20,"life":5})";
    const Vec3f near = {0, 0, 0}, far = {5000, 0, 0};
    const TextId id = *TextId::parse("my_mod:model_tower");
    const auto after = [&](const Vec3f& eye, float step) {
        ModelEmitters emitters;
        Effects effects(nullptr);
        for (int i = 0; i < static_cast<int>(std::lround(2 / step)); i++) {
            emitters.emit(effects, id, model, {{0, 0, 0}, {0, 0, 0, 1}}, PartClock(), step, std::span(&eye, 1));
        }
        return effects.count();
    };
    const std::size_t slow = after(near, 1.0f / 20), fast = after(near, 1.0f / 200);
    std::printf("      %zu and %zu puffs in 2 seconds\n", slow, fast);
    expect(slow >= 25 && slow <= 55 && fast >= 20 && fast <= 60, "as much smoke at any frame rate");
    expect(after(far, 1.0f / 20) == 0, "none where nobody sees it");
}

}  // namespace

int main() {
    testLightsOnParts();
    testSpotFromAbove();
    testEmitters();
    testLightning();
    testLookRound();
    testOldPose();
    testFastWheels();
    testAttachments();
    testBetweenSteps();
    testFrameRate();
    testModes();
    testButtons();
    testSplitScreen();
    testMarks();
    testMarksOfMods();
    testFreeCars();
    testSeats();
    testPeople();
    testParticles();
    return finishTest("race_view_test");
}
