// How free cars drive: speeds, braking, bends, hills, jumps, walls, crashes, all with numbers and the same with every length of the
// race's steps; and minutes of wild driving on the ROM's tracks. What tells a car where to go is in free_cars_test. Needs the ROM.
#include "session.hpp"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <format>
#include <limits>

#include "../assets/read_file.hpp"
#include "assets/asset_names.hpp"
#include "assets/assets.hpp"
#include "game/cars/car_body.hpp"
#include "game/cars/car_physics.hpp"
#include "game/cars/car_solids.hpp"
#include "game/cars/car_tuning.hpp"
#include "game/cars/free_cars.hpp"
#include "game/core/float_mode.hpp"
#include "game/physics/collisions.hpp"
#include "game/race/race_content.hpp"
#include "game/race/race_step.hpp"
#include "game/race/spawn_plan.hpp"
#include "game/traffic/spawn.hpp"
#include "net/world_parts.hpp"
#include "worlds/added_world.hpp"
#include "worlds/road_ground.hpp"

namespace {

constexpr int RATES[] = {25, 17, 60};
constexpr int TAXI = 9, POLICE = 29, AMBULANCE = 31, TRUCK = 39;
constexpr float LEVEL = 10;  // metres: the height of the made-up ground

bool isNear(float value, float wanted, float part) { return std::fabs(value - wanted) <= std::fabs(wanted) * part; }
std::string dec(float value, int digits = 1) { return std::format("{:.{}f}", static_cast<double>(value), digits); }

// 5 kilometres each way of the same ground, which goes up and down along x as the function says.
template <typename Height>
WorldMap groundLike(const WorldMap& map, Height height, Surface surface = Surface::ROAD) {
    constexpr int WIDTH = 20, CELL = 1000, STRIPS = 50;
    WorldMap made;
    made.width = WIDTH;
    made.cell_size = CELL;
    made.object_kinds = map.object_kinds;
    made.cells.resize(WIDTH * WIDTH);
    for (int x = 0; x < WIDTH; x++) {
        for (int y = 0; y < WIDTH; y++) {
            WorldCell& cell = made.cells[static_cast<std::size_t>(x * WIDTH + y)];
            cell.exists = true;
            cell.area = 0;
            cell.middle = {(static_cast<float>(x) - 9.5f) * 250, (static_cast<float>(y) - 9.5f) * 250, 0};
            for (int i = 0; i <= STRIPS; i++) {
                const float at = cell.middle.x - 125 + static_cast<float>(i) * 5;
                const auto z = static_cast<std::int16_t>(std::lround(height(at) * 8));
                const auto corner_x = static_cast<std::int16_t>(-500 + i * 20);
                cell.ground_corners.push_back({corner_x, -500, z});
                cell.ground_corners.push_back({corner_x, 500, z});
            }
            for (std::uint32_t i = 0; i < STRIPS * 2; i += 2) {
                cell.ground_triangles.push_back({i, i + 1, i + 3});
                cell.ground_triangles.push_back({i, i + 3, i + 2});
            }
            cell.ground_groups = {{surface, 0, STRIPS * 2}};
            cell.squares.resize(WorldCell::SQUARES * WorldCell::SQUARES);
            for (CellSquare& square : cell.squares) {
                square.ground = {0, 1};
            }
        }
    }
    return made;
}

void addWall(WorldMap& map, const Wall& wall) {
    for (WorldCell& cell : map.cells) {
        cell.wall_numbers.push_back(static_cast<std::uint32_t>(cell.walls.size()));
        cell.walls.push_back(wall);
        for (CellSquare& square : cell.squares) {
            square.walls = {0, static_cast<std::uint32_t>(cell.walls.size())};
        }
    }
}

// Cars on such ground, without a race around them.
class TestGround {
public:
    TestGround(const Content& content, const WorldMap& map, int rate) : m_map(map), m_rate(rate) {
        world.content = content;
        world.rules.steps_per_second = rate;
    }

    // The next one makes this no longer valid: with several cars see at().
    Vehicle& add(int model, const Vec3f& pos, float heading = 0, const Vec3f& vel = {}) {
        Vehicle& car = *world.vehicles.find(addFreeCar(world, model, pos, heading));
        car.orders.has_controls = true;
        car.body.vel = car.body.vel_next = vel;
        return car;
    }
    Vehicle& at(std::size_t number) { return *world.vehicles.find(world.race.traffic[number]); }
    void step() {
        const ConsoleFloats float_mode;
        Ride ride(world, m_map, makeStepLength(world.rules.stepSeconds()), events);
        world.step++;
        for (const VehicleId id : byAge(world.vehicles)) {
            stepFreeCar(ride, *world.vehicles.find(id));
        }
    }
    void run(float seconds) {
        for (int i = 0; i < static_cast<int>(seconds * static_cast<float>(m_rate)); i++) {
            step();
        }
    }
    // Seconds until it is so. No more than a minute and a half.
    template <typename IsSo>
    float runUntil(IsSo is_so) {
        int steps = 0;
        while (!is_so() && steps < 90 * m_rate) {
            step();
            steps++;
        }
        return static_cast<float>(steps) / static_cast<float>(m_rate);
    }
    float hardest(RideEventKind kind) const {
        float strength = 0;
        for (const RideEvent& event : events) {
            strength = event.kind == kind ? std::max(strength, event.strength) : strength;
        }
        return strength;
    }

    World world;
    std::vector<RideEvent> events;

private:
    const WorldMap& m_map;
    int m_rate;
};

float speedOf(const Vehicle& car) { return RR_vec3Length(car.body.vel_next); }
float heightOf(const Vehicle& car) { return car.body.pos_next.z; }

// --- Each kind of car on a level road ---

struct Numbers {
    float to_27 = 0;
    float braking = 0;  // metres from 27 metres a second, or its highest speed
    float brakes_from = 0;
    float fastest = 0;
    float tightest = 0;  // the smallest circle's radius
    float bend = 0;      // the same at 20 metres a second
};

float circleAt(TestGround& ground, int model, float speed, float steer) {
    Vehicle& car = ground.add(model, {-500, 0, LEVEL}, 0, {speed, 0, 0});
    float way = 0;
    float turn = 0;
    for (int i = 0; i < 20 * ground.world.rules.steps_per_second; i++) {
        car.orders.controls = {.steer = steer, .throttle = speedOf(car) < speed ? 1.0f : 0.0f};
        ground.step();
        if (i > 10 * ground.world.rules.steps_per_second) {
            way += speedOf(car);
            turn += std::fabs(car.body.ang_vel_next.z);
        }
    }
    ground.world.vehicles = {};
    ground.world.race.traffic.clear();
    return way / turn;
}

Numbers measure(const Content& content, const WorldMap& level, int model, int rate) {
    Numbers numbers;
    TestGround ground(content, level, rate);
    Vehicle& car = ground.add(model, {-2400, 0, LEVEL});
    ground.run(1);
    car.orders.controls = {.throttle = 1};
    numbers.to_27 = ground.runUntil([&] { return speedOf(car) >= 27; });
    numbers.brakes_from = speedOf(car);
    const float from = car.body.pos_next.x;
    car.orders.controls = {.brake = 1};
    ground.runUntil([&] { return speedOf(car) < 0.1f; });
    numbers.braking = car.body.pos_next.x - from;
    // Nearly there already, as the last bit takes long.
    car.body.pos_next = {-2400, 0, LEVEL};
    car.body.vel_next = {tuningOf(car).fastest * 0.95f, 0, 0};
    car.orders.controls = {.throttle = 1};
    ground.run(40);
    numbers.fastest = speedOf(car);
    ground.world.vehicles = {};
    ground.world.race.traffic.clear();
    numbers.tightest = circleAt(ground, model, 3, 1);
    numbers.bend = circleAt(ground, model, 20, -1);
    return numbers;
}

void testLevelRoad(const Content& content, const WorldMap& level) {
    float worst_rate = 0;
    float worst_braking = 0;
    float worst_circle = 0;
    float worst_bend = 0;
    for (const int model : {TAXI, POLICE, 10, 22, AMBULANCE, TRUCK}) {
        const Numbers usual = measure(content, level, model, RATES[0]);
        Vehicle car;
        car.kind = content.vehicles[static_cast<std::size_t>(model)].kind;
        car.wheelbase = content.vehicles[static_cast<std::size_t>(model)].length * 0.666f;
        car.height = content.vehicles[static_cast<std::size_t>(model)].height;
        const CarTuning tuning = tuningOf(car);
        const float says_braking = brakeDistance(tuning, usual.brakes_from, 0);
        const float says_circle = turnRadius(car, tuning, 3);
        const float says_bend = turnRadius(car, tuning, 20);
        std::printf(
            "      model %d: 0 to 27 m/s in %s s, fastest %s m/s, brakes in %s m (says %s), circle %s m (says %s), bend at 20 m/s %s m (says %s)\n",
            model, dec(usual.to_27).c_str(), dec(usual.fastest).c_str(), dec(usual.braking).c_str(), dec(says_braking).c_str(),
            dec(usual.tightest).c_str(), dec(says_circle).c_str(), dec(usual.bend).c_str(), dec(says_bend).c_str());
        expect(isNear(usual.fastest, tuning.fastest, 0.01f), "it gets as fast as its tuning says");
        // They may promise a little too little, but never too much.
        worst_braking = std::max(worst_braking, std::fabs(says_braking / usual.braking - 1.03f));
        worst_circle = std::max(worst_circle, std::fabs(says_circle / usual.tightest - 1.02f));
        worst_bend = std::max(worst_bend, std::fabs(says_bend / usual.bend - 1.05f));
        for (const int rate : {17, 60}) {
            const Numbers other = measure(content, level, model, rate);
            // It is only looked at once a step, when it is that fast and when it stands.
            worst_rate = std::max(
                {worst_rate, std::fabs(other.to_27 - usual.to_27) / usual.to_27, std::fabs(other.fastest / usual.fastest - 1),
                 std::fabs(other.tightest / usual.tightest - 1), std::fabs(other.bend / usual.bend - 1),
                 std::fabs(other.braking / other.brakes_from / other.brakes_from * usual.brakes_from * usual.brakes_from / usual.braking - 1)});
        }
    }
    check(worst_braking < 0.05f, "brakeDistance() is right, " + dec(worst_braking * 100) + "% off at most");
    check(worst_circle < 0.03f, "turnRadius() is right when crawling, " + dec(worst_circle * 100) + "% off at most");
    check(worst_bend < 0.06f, "and in a fast bend, " + dec(worst_bend * 100) + "% off at most");
    check(worst_rate < 0.02f, "17, 25 and 60 steps a second give the same, " + dec(worst_rate * 100) + "% apart at most");
}

// All of them get going, straight on, and stand on the ground.
void testEveryModel(const Content& content, const WorldMap& level) {
    int wrong = 0;
    for (int model = 0; model < static_cast<int>(content.vehicles.size()); model++) {
        TestGround ground(content, level, 25);
        Vehicle& car = ground.add(model, {0, 0, LEVEL + 1});
        ground.run(2);
        const bool stands = std::fabs(heightOf(car) - LEVEL) < 0.03f && car.body.axes_next.z.z > 0.999f && speedOf(car) == 0;
        car.orders.controls = {.throttle = 1};
        ground.run(5);
        const bool drives = speedOf(car) > 10 && std::fabs(car.body.pos_next.y) < 0.1f;
        wrong += stands && drives ? 0 : 1;
    }
    check(wrong == 0, std::format("{} models stand and drive", content.vehicles.size()));
}

void testSurfaces(const Content& content, const WorldMap& map) {
    std::map<Surface, float> braking;
    for (const Surface surface : {Surface::ROAD, Surface::GRASS, Surface::DIRT_ROAD}) {
        const WorldMap kind = groundLike(map, [](float) { return LEVEL; }, surface);
        TestGround ground(content, kind, 25);
        Vehicle& car = ground.add(TAXI, {0, 0, LEVEL}, 0, {25, 0, 0});
        car.orders.controls = {.brake = 1};
        ground.runUntil([&] { return speedOf(car) < 0.1f; });
        braking[surface] = car.body.pos_next.x;
        const float says = brakeDistance(tuningOf(car), 25, 0, gripOn(content.ride_tuning.surfaces, surface));
        expect(says > braking[surface] && says < braking[surface] * 1.35f, "brakeDistance() goes by the ground");
    }
    check(braking[Surface::GRASS] > braking[Surface::ROAD] * 1.1f, "from 25 m/s: " + dec(braking[Surface::ROAD]) + " m on a road, " +
                                                                       dec(braking[Surface::DIRT_ROAD]) + " on a dirt road, " +
                                                                       dec(braking[Surface::GRASS]) + " on grass");
}

// Water and grass hold cars back, but nobody stays there for ever, the heaviest neither.
void testSoftGround(const Content& content, const WorldMap& map) {
    const auto speedAfter = [&](int model, Surface surface, float hill) {
        const WorldMap ground_map = groundLike(map, [&](float x) { return 1000 + x * hill; }, surface);
        TestGround ground(content, ground_map, 25);
        Vehicle& car = ground.add(model, {0, 0, 1000});
        car.orders.controls = {.throttle = 1};
        ground.run(8);
        return car.body.vel_next.x;
    };
    for (const int model : {TAXI, AMBULANCE, TRUCK}) {
        const float in_water = speedAfter(model, Surface::WATER, 0);
        const float on_grass = speedAfter(model, Surface::GRASS, 0.2f);
        check(in_water > 3 && on_grass > 1, std::format("model {} gets to {} m/s in water and to {} up a hill of grass, in 8 s", model, dec(in_water), dec(on_grass)));
    }
}

// On a ridge that its belly lies on, and neither end reaches the ground well.
void testRidge(const Content& content, const WorldMap& map) {
    const WorldMap ridge = groundLike(map, [](float x) { return LEVEL + std::max(0.0f, 2 - std::fabs(x) * 0.4f); });
    for (const int model : {TAXI, AMBULANCE, TRUCK}) {
        TestGround ground(content, ridge, 25);
        Vehicle& car = ground.add(model, {0, 0, LEVEL + 2.5f});
        car.orders.controls = {.brake = 1};
        ground.run(1);
        car.orders.controls = {.throttle = 1};
        ground.run(8);
        expect(car.body.pos_next.x > 10, std::format("model {} gets off a ridge, {} m", model, dec(car.body.pos_next.x)).c_str());
    }
}

// --- Hills and jumps ---

void testHill(const Content& content, const WorldMap& map) {
    for (const float hill : {0.1f, 0.25f}) {
        const WorldMap slope = groundLike(map, [&](float x) { return 1000 + x * hill; });
        for (const int model : {TAXI, TRUCK}) {
            TestGround ground(content, slope, 25);
            Vehicle& car = ground.add(model, {-1000, 0, 1000 - 1000 * hill});
            car.orders.controls = {.brake = 1};
            ground.run(3);
            const float from = car.body.pos_next.x;
            ground.run(20);
            expect(car.body.pos_next.x == from, "with the brake on it stays on a hill");
            car.orders.controls = {};
            ground.run(3);
            const float rolls = car.body.vel_next.x;
            car.orders.controls = {.throttle = 1};
            ground.run(20);
            const float climbs = car.body.vel_next.x;
            car.body.vel_next = {-20, 0, -20 * hill};
            const float top = car.body.pos_next.x;
            car.orders.controls = {.brake = 1};
            ground.runUntil([&] { return speedOf(car) < 0.1f; });
            const float down = top - car.body.pos_next.x;
            check(rolls < -3 && climbs > 10 && down < brakeDistance(tuningOf(car), 20, 0) * 1.5f,
                  std::format("model {} on a slope of {}%: rolls down {} m/s in 3 s, climbs {} m/s in 20 s, brakes down from 20 m/s in {} m", model,
                              static_cast<int>(hill * 100 + 0.5f), dec(-rolls), dec(climbs), dec(down)));
        }
    }
}

void testJump(const Content& content, const WorldMap& map) {
    const WorldMap ramp = groundLike(map, [](float x) { return x < 0 || x > 22 ? LEVEL : LEVEL + x * 0.2f; });
    for (const int model : {TAXI, TRUCK}) {
        std::map<int, float> air;
        for (const int rate : RATES) {
            TestGround ground(content, ramp, rate);
            Vehicle& car = ground.add(model, {-40, 0, LEVEL}, 0, {30, 0, 0});
            for (int i = 0; i < 6 * rate; i++) {
                car.orders.controls = {.throttle = speedOf(car) < 30 ? 1.0f : 0.0f};
                ground.step();
                air[rate] = std::max(air[rate], car.state.motion.air_seconds);
            }
            expect(std::fabs(heightOf(car) - LEVEL) < 0.05f && car.body.axes_next.z.z > 0.99f && speedOf(car) > 25, "it drives on after a jump");
            expect(ground.hardest(RideEventKind::VEHICLE_LANDS) > 5, "VEHICLE_LANDS");
        }
        check(air[25] > 0.35f && isNear(air[17], air[25], 0.15f) && isNear(air[60], air[25], 0.15f),
              std::format("model {} jumps for {}, {} and {} s", model, dec(air[25], 2), dec(air[17], 2), dec(air[60], 2)));
    }
}

void testFall(const Content& content, const WorldMap& map) {
    const WorldMap cliff = groundLike(map, [](float x) { return x < 0 ? 40.0f : 10.0f; });
    TestGround ground(content, cliff, 25);
    Vehicle& car = ground.add(TAXI, {-30, 0, 40}, 0, {15, 0, 0});
    car.orders.controls = {.throttle = 0.5f};
    ground.run(3);
    car.orders.controls = {.brake = 1};
    ground.run(9);
    check(std::fabs(heightOf(car) - 10) < 0.05f && car.body.axes_next.z.z > 0.99f, "after a fall of 30 metres it stands on its wheels again");
}

void testUpright(const Content& content, const WorldMap& level) {
    for (const int model : {TAXI, AMBULANCE, TRUCK}) {
        for (const float roll : {1.6f, 3.1f, -1.6f}) {
            TestGround ground(content, level, 25);
            Vehicle& car = ground.add(model, {0, 0, LEVEL + 4}, 0.5f);
            car.body.quat_next = RR_quatMul(car.body.quat_next, RR_quatFromAxisAngle({1, 0, 0}, roll));
            car.body.axes_next = RR_quatToAxes(car.body.quat_next);
            const float seconds =
                ground.runUntil([&] { return ground.world.step > 50 && car.body.axes_next.z.z > 0.98f && car.state.motion.wheels_down == 4; });
            expect(seconds > 2 && seconds < 8 && RR_vec3Distance(car.body.pos_next, {0, 0, LEVEL}) < 6,
                   std::format("model {} is back on its wheels after {} s", model, dec(seconds)).c_str());
        }
    }
    check(true, "cars on their side or their roof get back on their wheels");
}

// --- Walls and crashes ---

void testWall(const Content& content, const WorldMap& level) {
    WorldMap map = level;
    addWall(map, {.kind = WallKind::SHEET, .a = {50, -400, LEVEL - 1}, .b = {50, 400, LEVEL - 1}, .c = {}, .height = 5});
    for (const int model : {TAXI, TRUCK}) {
        for (const float angle : {0.0f, 0.3f, 0.8f, 1.3f}) {
            for (const int rate : RATES) {
                TestGround ground(content, map, rate);
                Vehicle& car = ground.add(model, {20, -30, LEVEL}, angle, {27 * std::cos(angle), 27 * std::sin(angle), 0});
                float farthest = 0;
                for (int i = 0; i < 4 * rate; i++) {
                    car.orders.controls = {.throttle = i < rate * 2 ? 1.0f : 0.0f};
                    ground.step();
                    const Vec3f nose = RR_vec3Add(car.body.pos_next, RR_vec3Scale(car.body.axes_next.x, car.length * 0.5f));
                    farthest = std::max({farthest, nose.x, car.body.pos_next.x + car.width * 0.4f});
                }
                const float hit = ground.hardest(RideEventKind::VEHICLE_HIT_THING);
                const bool is_fine = farthest < 50.25f && car.body.axes_next.z.z > 0.98f && hit > 27 * std::cos(angle) * 0.7f;
                expect(
                    is_fine,
                    std::format("model {} at {} against a wall: {} m into it, hit {}", model, dec(angle), dec(farthest - 50, 2), dec(hit)).c_str());
                if (angle > 1) {
                    expect(speedOf(car) > 15, "it slides along a wall");
                }
            }
        }
    }
    check(true, "a wall holds cars from every side");
}

// Turning it back onto its wheels hasn't helped, so it is put beside the place: not on the truck that stands there, and without a
// way that somebody could be hit by.
void testPutBeside(const Content& content, const WorldMap& level) {
    for (const int rate : RATES) {
        TestGround ground(content, level, rate);
        ground.add(TAXI, {0, 0, LEVEL});
        ground.add(TRUCK, {5, 0, LEVEL}, 1.57f);
        Vehicle& car = ground.at(0);
        ground.step();
        car.state.motion.righting = 0.001f;
        car.state.motion.was_righted = true;
        float longest = 0;
        for (int i = 0; i < rate; i++) {
            ground.step();
            longest = std::max(longest, RR_vec3Length(car.body.step));
        }
        const float moved = RR_vec3Distance(car.body.pos_next, {0, 0, LEVEL});
        expect(moved > 2.5f && longest < 0.1f && ground.hardest(RideEventKind::VEHICLES_CRASH) == 0,
               std::format("it is put {} m further, not into a truck, no step longer than {} m", dec(moved), dec(longest, 2)).c_str());
    }
}

// It rests, until something gives it a speed.
void testRest(const Content& content, const WorldMap& level) {
    TestGround ground(content, level, 25);
    Vehicle& car = ground.add(TAXI, {0, 0, LEVEL});
    ground.run(3);
    const Vec3f place = car.body.pos_next;
    ground.run(3);
    expect(RR_vec3Distance(place, car.body.pos_next) == 0, "a car at rest stays exactly where it is");
    car.body.vel_next = {10, 0, 0};
    ground.run(1);
    check(car.body.pos_next.x > place.x + 5, "and rolls on when it gets a speed");
}

// What a race itself puts there.
void testPlacedObjects(const Content& content, const WorldMap& level) {
    int tested = 0;
    for (const bool is_box : {true, false}) {
        const auto isSolid = [&](const ObjectKind& kind) { return kind.is_box == is_box && !kind.is_pickup && kind.height_cm > 150 && kind.width_cm > 30 && kind.width_cm < 400; };
        const auto kind = std::ranges::find_if(level.object_kinds, isSolid);
        if (kind == level.object_kinds.end()) {
            continue;
        }
        const int number = static_cast<int>(kind - level.object_kinds.begin());
        for (const int rate : RATES) {
            TestGround ground(content, level, rate);
            ground.world.placed_objects.push_back({number, {20, 0, LEVEL}, {0, 0, 0, 1}});
            const Vehicle& car = ground.add(TAXI, {0, 0, LEVEL}, 0, {50, 0, 0});
            ground.run(1);
            const bool is_hit = std::ranges::any_of(ground.events, [&](const RideEvent& event) {
                return event.kind == RideEventKind::VEHICLE_HIT_THING && event.object_kind == number && event.strength > 40;
            });
            tested += is_hit && car.body.pos_next.x < 20 ? 1 : 0;
        }
    }
    check(tested == 6, "placed boxes and posts stop a car at 50 m/s");
}

struct Crash {
    float speed_a = 0, speed_b = 0;
    float momentum = 0;  // left of it
    float strength = 0;
};

Crash crash(const Content& content, const WorldMap& level, int rate, int model_a, int model_b, float heading_b) {
    TestGround ground(content, level, rate);
    ground.add(model_a, {0, 0, LEVEL}, 0, {20, 0, 0});
    ground.add(model_b, {40, 0, LEVEL}, heading_b);
    const Vehicle& a = ground.at(0);
    const Vehicle& b = ground.at(1);
    ground.runUntil([&] { return ground.hardest(RideEventKind::VEHICLES_CRASH) > 0; });
    ground.run(0.2f);
    const float mass_a = tuningOf(a).mass;
    const float mass_b = tuningOf(b).mass;
    Crash result = {a.body.vel_next.x, b.body.vel_next.x, 0, ground.hardest(RideEventKind::VEHICLES_CRASH)};
    result.momentum = (mass_a * result.speed_a + mass_b * result.speed_b) / (mass_a * 20);
    ground.run(4);
    expect(RR_vec3Distance(a.body.pos_next, b.body.pos_next) > (a.width + b.width) * 0.45f, "they aren't in each other");
    return result;
}

void testCrashes(const Content& content, const WorldMap& level) {
    for (const int rate : RATES) {
        const Crash same = crash(content, level, rate, TAXI, TAXI, 0);
        check(isNear(same.speed_a, same.speed_b, 0.3f) && same.momentum > 0.8f && same.momentum < 1,
              std::format("a taxi with 20 m/s into another one: {} and {} m/s", dec(same.speed_a), dec(same.speed_b)));
        const Crash heavy = crash(content, level, rate, TRUCK, TAXI, 0);
        check(heavy.speed_a > 14 && heavy.speed_b > 12, std::format("a truck into a taxi: {} and {} m/s", dec(heavy.speed_a), dec(heavy.speed_b)));
        const Crash light = crash(content, level, rate, TAXI, TRUCK, 0);
        check(light.speed_a < 4 && light.speed_b < 4 && light.speed_b > 1,
              std::format("a taxi into a truck: {} and {} m/s", dec(light.speed_a), dec(light.speed_b)));
        crash(content, level, rate, TRUCK, TAXI, 1.57f);
        crash(content, level, rate, TAXI, TAXI, 1);
    }
}

// Nothing moves one of the traffic, and it pushes a free one away.
void testTraffic(const Content& content, const WorldMap& level) {
    TestGround ground(content, level, 25);
    ground.add(TAXI, {40, 0, LEVEL});
    ground.add(TRUCK, {0, 0, LEVEL}, 0, {20, 0, 0});
    Vehicle& traffic = ground.at(0);
    Vehicle& car = ground.at(1);
    traffic.is_free = false;
    const ConsoleFloats float_mode;
    for (int i = 0; i < 100; i++) {
        Ride ride(ground.world, level, makeStepLength(ground.world.rules.stepSeconds()), ground.events);
        stepFreeCar(ride, car);
    }
    check(traffic.body.pos_next.x == 40 && RR_vec3Length(traffic.body.impulse) == 0 &&
              car.body.pos_next.x < 40 - (car.length + traffic.length) * 0.5f + 0.1f,
          "a truck stops at a car of the traffic, which stays where it is");
    traffic.body.pos = traffic.body.pos_next = {car.body.pos_next.x + 15, 0, LEVEL};
    traffic.body.speed = 10;
    traffic.body.axes_next = traffic.body.axes = {{-1, 0, 0}, {0, -1, 0}, {0, 0, 1}};
    const float from = car.body.pos_next.x;
    car.number = -1;  // so it is moved before
    for (int i = 0; i < 50; i++) {
        traffic.body.pos = traffic.body.pos_next;
        traffic.body.pos_next.x -= 0.4f;
        RR_bodyStepDelta(traffic.body);
        Ride ride(ground.world, level, makeStepLength(ground.world.rules.stepSeconds()), ground.events);
        stepFreeCar(ride, car);
    }
    check(car.body.pos_next.x < from - 5, "and is pushed on by it: " + dec(from - car.body.pos_next.x) + " m");
}

// The bikes, the riders and the people feel the same from a free car as from the traffic, to the last bit; only the car does too.
void testBikes(const Content& content, const WorldMap& map) {
    World world;
    world.content = content;
    world.rules.vehicles_per_km = 0;
    world.rules.police.per_km = 0;
    world.rules.police.most_riders = 0;
    world.rules.computer_riders.count = 0;
    startRace(world, baseId(TRACK_BAYSIDE));
    const RiderId id = addRider(world, "Ann", content.bikes[0].id, RiderControl::PLAYER);
    std::vector<RideEvent> events;
    for (int i = 0; i < 30; i++) {
        stepRace(world, map, std::vector<RiderInput>(world.riders.slotCount()), events);
    }
    const Vec3f place = world.riders.find(id)->machine.body.pos;
    int touches = 0;
    int differences = 0;
    float most_push = 0;
    for (int i = 0; i < 24; i++) {
        const float angle = static_cast<float>(i) * 0.26f;
        const Vec3f way = {std::cos(angle), std::sin(angle), 0};
        World with_free = world;
        const VehicleId car_id =
            addFreeCar(with_free, i % 2 == 0 ? TAXI : TRUCK, RR_vec3Add(place, RR_vec3Scale(way, i % 2 == 0 ? 3.0f : 5.0f)), 0.4f);
        Vehicle& free_car = *with_free.vehicles.find(car_id);
        free_car.body.vel = free_car.body.vel_next = {3, 1, 0};
        free_car.body.pos_next = RR_vec3Add(free_car.body.pos, {0.12f, 0.04f, 0});
        RR_bodyStepDelta(free_car.body);
        Rider& rider = *with_free.riders.find(id);
        for (Body* const body : {&rider.machine.body, &rider.body.body}) {
            body->vel = body->vel_next = RR_vec3Scale(way, 25);
            body->pos_next = RR_vec3Add(body->pos, way);
            RR_bodyStepDelta(*body);
        }
        World with_traffic = with_free;
        with_traffic.vehicles.find(car_id)->is_free = false;
        const ConsoleFloats float_mode;
        std::array<std::vector<RideEvent>, 2> heard;
        World* const worlds[] = {&with_free, &with_traffic};
        for (std::size_t w = 0; w < 2; w++) {
            Ride ride(*worlds[w], map, makeStepLength(0.04f), heard[w]);
            RR_collideAll(ride);
        }
        differences +=
            partOf(with_free, {PartKind::RIDER, id.index}) == partOf(with_traffic, {PartKind::RIDER, id.index}) && heard[0].size() == heard[1].size()
                ? 0
                : 1;
        const float push = RR_vec3Length(with_free.vehicles.find(car_id)->body.impulse);
        touches += push > 0 ? 1 : 0;
        most_push = std::max(most_push, push / tuningOf(free_car).mass);
        expect(RR_vec3Length(with_traffic.vehicles.find(car_id)->body.impulse) == 0, "nothing moves the traffic");
    }
    check(touches > 10 && differences == 0,
          std::format("a bike feels the same from a free car as from the traffic, {} times of {}; the car gets up to {} m/s", 24 - differences,
                      touches, dec(most_push)));
}

// --- Roads that a mod has drawn ---

// Over the road of a track and back again, with a bridge now and then.
WorldRoad drawnRoad(const WorldMap& map, const TrackPath& path, float width) {
    constexpr float FROM = 1000, LENGTH = 1200, EVERY = 60, ASIDE = 45, LIFT = 5;
    WorldRoad road;
    road.name = "Test";
    road.is_race = true;
    road.width = width;
    for (int number = 0; static_cast<float>(number) * EVERY < LENGTH; number++) {
        int node = 0;
        float t = 0;
        RR_pathPlaceAt(path, FROM + static_cast<float>(number) * EVERY, 0, node, t);
        const Vec2f middle = RR_bezier2Point(path.nodeCurve(node), t);
        const Vec2f left = RR_bezier2Normal(path.nodeCurve(node), t);
        const float out = ASIDE * static_cast<float>(number % 5 - 2) / 2;
        const Vec2f place = {middle.x + left.x * out, middle.y + left.y * out};
        const std::optional<GroundSample> ground = groundNear(map, place.x, place.y, number == 0 ? 1000 : road.points.back().position.z);
        if (ground) {
            road.points.push_back({{place.x, place.y, ground->height}, number % 6 == 3 ? LIFT : 0});
        }
    }
    return road;
}

void testDrawnRoads(Assets& assets, const Content& content) {
    constexpr int CARS = 8, SECONDS = 20;
    for (const float width : {12.0f, 5.0f}) {
        WorldFile file;
        file.roads.push_back(drawnRoad(assets.world, *content.tracks.find(*TextId::parse("base:track_downtown"))->path, width));
        AddedWorlds added = addWorlds(assets.world, assets.tracks, std::vector<ModWorld>{{"my_world", file, 1, {}}});
        const Content with_road = raceContent(assets);
        const TextId id = trackIdOf("my_world", 0);
        const TrackKind* const track = with_road.tracks.find(id);
        expect(track != nullptr && track->path, "the drawn road is a track");
        for (const int rate : RATES) {
            World world;
            world.content = with_road;
            world.rules.steps_per_second = rate;
            world.rules.computer_riders.count = 0;
            world.rules.vehicles_per_km = 0;
            startRace(world, id);
            std::vector<VehicleId> cars;
            for (int i = 0; i < CARS; i++) {
                cars.push_back(addVehicle(world, *track->path, i * 5, 40 + static_cast<float>(i) * 60, 1));
                Vehicle& car = *world.vehicles.find(cars.back());
                takeOver(world, car);
                car.orders.speed = 12;
            }
            std::vector<RideEvent> events;
            float way = 0;
            int below = 0;
            for (int step = 0; step < SECONDS * rate; step++) {
                stepRace(world, assets.world, {}, events);
                for (const VehicleId car_id : cars) {
                    const Body& body = world.vehicles.find(car_id)->body;
                    way += body.speed * world.rules.stepSeconds();
                    const std::optional<GroundSample> ground = groundNear(assets.world, body.pos_next.x, body.pos_next.y, body.pos_next.z);
                    below += ground && ground->height > body.pos_next.z + 1 ? 1 : 0;
                }
            }
            check(way > CARS * 120 && below < rate,
                  std::format("on a drawn road {} m wide, {} steps a second: {} m each, {} steps below it", dec(width, 0), rate, dec(way / CARS, 0), below));
        }
        removeWorlds(assets.world, assets.tracks, added);
    }
}

// --- Sliding ---

void testHandbrake(const Content& content, const WorldMap& level) {
    TestGround ground(content, level, 25);
    Vehicle& car = ground.add(TAXI, {0, 0, LEVEL}, 0, {20, 0, 0});
    float most_slip = 0;
    float slip = 0;
    float most_spin = 0;
    for (int i = 0; i < 150; i++) {
        car.orders.controls = i < 25 ? CarControls{.steer = 1, .has_handbrake = true} : CarControls{.throttle = 0.5f};
        ground.step();
        slip = std::fabs(std::atan2(RR_vec3Dot(car.body.vel_next, car.body.axes_next.y), RR_vec3Dot(car.body.vel_next, car.body.axes_next.x)));
        most_slip = std::max(most_slip, slip);
        most_spin = std::max(most_spin, std::fabs(car.body.ang_vel_next.z));
    }
    check(most_slip > 0.5f && slip < 0.1f && most_spin < 3 && ground.hardest(RideEventKind::TIRES_SLIDE) > 5,
          std::format("with the handbrake it slides, up to {} degrees, and gets straight again", static_cast<int>(most_slip * 57.3f)));
}

// --- Minutes of it ---

struct WildCount {
    long steps = 0;
    int below = 0, stuck_deep = 0, helpless = 0, not_numbers = 0;
    int hits = 0, crashes = 0, landings = 0, slides = 0, righted = 0;
    double metres = 0;
    double microseconds = 0;
};

// Whoever drives there presses anything, mostly the throttle.
CarControls wildControls(Random& random, bool stands) {
    CarControls controls;
    const float what = RR_rand01(random);
    controls.throttle = what < 0.88f || stands ? 1.0f : 0.0f;
    controls.brake = controls.throttle > 0 ? 0.0f : 1.0f;
    controls.reverses = stands && what < 0.5f;
    controls.has_handbrake = !stands && RR_rand01(random) < 0.1f;
    const float bend = RR_rand01(random);
    controls.steer = bend < 0.5f && !controls.reverses ? 0 : (RR_rand01(random) * 2 - 1) * (bend < 0.85f ? 0.15f : 1);
    return controls;
}

void countCars(const World& world, const WorldMap& map, std::map<std::uint32_t, int>& deep_for, WildCount& count) {
    std::vector<RideEvent> events;
    World copy = world;
    const Ride ride(copy, map, makeStepLength(world.rules.stepSeconds()), events);
    for (const auto [id, car] : world.vehicles) {
        if (!car.is_free) {
            continue;
        }
        count.steps++;
        const Body& body = car.body;
        if (!std::isfinite(RR_vec3Length(body.pos_next) + RR_vec3Length(body.vel_next) + RR_vec3Length(body.ang_vel_next) + body.quat_next.w)) {
            count.not_numbers++;
            continue;
        }
        count.metres += static_cast<double>(speedOf(car) * world.rules.stepSeconds());
        CarBody shape(car, tuningOf(car));
        GroundPoint point;
        point.x = shape.middle.x * 4;
        point.y = shape.middle.y * 4;
        point.z = (shape.middle.z + 1) * 4;
        count.below += RR_objUpdateGround(ride.ground, point) && point.z / 4 > shape.middle.z + 0.8f ? 1 : 0;
        count.helpless += car.state.motion.helpless_seconds > 3 ? 1 : 0;
        count.righted += car.state.motion.was_righted ? 1 : 0;
        CarHit hit;
        const bool is_deep = NearSolids(ride, shape.middle, 14).collide(shape, hit) > 0.5f;
        deep_for[id.index] = is_deep ? deep_for[id.index] + 1 : 0;
        count.stuck_deep += deep_for[id.index] > world.rules.steps_per_second * 4 ? 1 : 0;
    }
}

void testWildly(const Content& content, const WorldMap& map) {
    constexpr int CARS = 20, SECONDS = 50;
    WildCount count;
    int number = 0;
    for (const auto& [id, track] : content.tracks) {
        number++;
        if (number % 6 != 1) {
            continue;
        }
        World world;
        world.content = content;
        world.rules.steps_per_second = RATES[number / 6 % 3];
        world.rules.computer_riders.count = 4;
        startRace(world, id);
        addRider(world, "Ann", content.bikes[0].id, RiderControl::PLAYER);
        Random random = world.random;
        for (int i = 0; i < number; i++) {
            RR_rand01(random);
        }
        std::vector<VehicleId> cars;
        for (int i = 0; i < CARS; i++) {
            const float dist = 50 + RR_rand01(random) * (track.path->path_length - 200);
            cars.push_back(
                addVehicle(world, *track.path, RR_randI(random, static_cast<int>(content.vehicles.size())), dist, i % 2 == 0 ? 1.0f : -1.0f));
            Vehicle& car = *world.vehicles.find(cars.back());
            takeOver(world, car);
            car.orders.has_controls = true;
        }
        std::map<std::uint32_t, int> deep_for;
        std::vector<RideEvent> events;
        std::optional<World> other;
        const int steps = SECONDS * world.rules.steps_per_second;
        for (int step = 0; step < steps; step++) {
            for (const VehicleId car_id : cars) {
                if (Vehicle* const car = world.vehicles.find(car_id); car != nullptr && RR_rand01(random) < 0.5f * world.rules.stepSeconds()) {
                    car->orders.controls = wildControls(random, speedOf(*car) < 2);
                    if (other) {
                        other->vehicles.find(car_id)->orders.controls = car->orders.controls;
                    }
                }
            }
            if (step == steps / 2) {
                // As it gets to another PC, where it goes on.
                other = World();
                other->content = content;
                for (const auto& [key, part] : partsOf(world)) {
                    expect(setPart(*other, key, part), "a part of the race");
                }
                expect(isWhole(*other, map), "another PC takes it");
            }
            events.clear();
            const auto begin = std::chrono::steady_clock::now();
            const std::vector<RiderInput> inputs(world.riders.slotCount());
            stepRace(world, map, inputs, events);
            count.microseconds += std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - begin).count();
            for (const RideEvent& event : events) {
                count.hits += event.kind == RideEventKind::VEHICLE_HIT_THING ? 1 : 0;
                count.crashes += event.kind == RideEventKind::VEHICLES_CRASH ? 1 : 0;
                count.landings += event.kind == RideEventKind::VEHICLE_LANDS ? 1 : 0;
                count.slides += event.kind == RideEventKind::TIRES_SLIDE ? 1 : 0;
            }
            if (other) {
                std::vector<RideEvent> unheard;
                stepRace(*other, map, inputs, unheard);
            }
            countCars(world, map, deep_for, count);
        }
        expect(partsOf(*other) == partsOf(world), "both PCs have the same race");
    }
    std::printf(
        "      %ld steps of a car, %.0f km: %d hits, %d crashes, %d landings, %d steps sliding, %d after it was righted; %.1f microseconds a car and "
        "step, with the rest of the race\n",
        count.steps, count.metres / 1000, count.hits, count.crashes, count.landings, count.slides, count.righted,
        count.microseconds / static_cast<double>(count.steps));
    check(count.not_numbers == 0, "wild driving: always numbers");
    check(count.below == 0, "never below the ground");
    check(count.stuck_deep == 0 && count.helpless == 0, "never in a wall or helpless for more than some seconds");
    check(count.metres > 100000 && count.hits > 100 && count.crashes > 20 && count.landings > 50, "and a lot of it");
}

// What costs the most, and what costs nothing.
void measureCost(const Content& content, const WorldMap& level) {
    TestGround ground(content, level, 25);
    for (int i = 0; i < 100; i++) {
        ground.add(i % 44, {static_cast<float>(i % 10) * 40 - 1000, static_cast<float>(i / 10) * 40, LEVEL});
    }
    const auto run = [&](const CarControls& controls) {
        for (auto [id, car] : ground.world.vehicles) {
            car.orders.controls = controls;
        }
        ground.run(2);
        const auto begin = std::chrono::steady_clock::now();
        ground.run(10);
        return std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - begin).count() / (100 * 250);
    };
    const double resting = run({.brake = 1});
    const double driving = run({.steer = 0.3f, .throttle = 0.5f});
    std::printf("      among 100 cars, a step of 1/25 s: %.1f microseconds for one that drives, %.1f for one that rests\n", driving, resting);
}

// Another PC may send anything.
void testHostile(const Content& content, const WorldMap& map) {
    World world;
    world.content = content;
    world.rules.computer_riders.count = 0;
    startRace(world, baseId(TRACK_BAYSIDE));
    const VehicleId id = addVehicle(world, *content.tracks.find(world.track)->path, TAXI, 500, 1);
    takeOver(world, *world.vehicles.find(id));
    std::vector<RideEvent> events;
    stepRace(world, map, {}, events);
    expect(isWhole(world, map), "a right one");
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const auto isTaken = [&](auto change) {
        World changed = world;
        change(*changed.vehicles.find(id));
        return isWhole(changed, map);
    };
    const bool is_any_taken =
        isTaken([&](Vehicle& car) { car.body.pos_next.x = nan; }) || isTaken([&](Vehicle& car) { car.body.vel_next.z = 1e20f; }) ||
        isTaken([&](Vehicle& car) { car.body.ang_vel_next.y = nan; }) || isTaken([&](Vehicle& car) { car.body.quat_next = {0, 0, 0, 0}; }) ||
        isTaken([&](Vehicle& car) { car.body.axes_next = {{0, 0, 0}, {0, 0, 0}, {0, 0, 0}}; }) ||
        isTaken([&](Vehicle& car) { car.body.impulse.x = nan; }) || isTaken([&](Vehicle& car) { car.state.motion.wheels_down = 5; }) ||
        isTaken([&](Vehicle& car) { car.state.motion.righting = nan; }) || isTaken([&](Vehicle& car) { car.state.motion.steer_angle = nan; });
    check(!is_any_taken, "a car that is no whole one isn't taken");
    // Odd, but possible: it comes back into the world, or stays where it is.
    Vehicle& car = *world.vehicles.find(id);
    car.length = car.width = car.height = car.wheelbase = 0;
    car.body.vel_next = {9000, -9000, 9000};
    car.body.ang_vel_next = {9000, 0, 9000};
    car.body.impulse = {1e8f, 0, 1e8f};
    for (int i = 0; i < 200; i++) {
        stepRace(world, map, {}, events);
    }
    check(std::isfinite(RR_vec3Length(world.vehicles.find(id)->body.pos_next)), "an odd one stays a car");
}

// As mods change them: everything on wheels, as fast and turning as hard as its driver can, and on its wheels all the time.
void testValues(const Content& content, const WorldMap& level) {
    TestGround ground(content, level, 25);
    const auto drive = [&](int model, const CarValues& values, float speed) {
        Vehicle& car = ground.add(model, {-500, 0, LEVEL}, 0, {speed, 0, 0});
        car.values = values;
        float way = 0, turn = 0, lowest = 1;
        for (int i = 0; i < 12 * 25; i++) {
            // To one side and suddenly to the other.
            car.orders.controls = {.steer = i < 100 ? -1.0f : 1.0f, .throttle = speedOf(car) < speed ? 1.0f : 0.0f};
            ground.step();
            lowest = std::min(lowest, car.body.axes_next.z.z);
            if (i > 200) {
                way += speedOf(car);
                turn += std::fabs(car.body.ang_vel_next.z);
            }
        }
        ground.world.vehicles = {};
        ground.world.race.traffic.clear();
        return std::pair{way / turn, lowest};
    };
    float worst = 0, lowest = 1;
    for (const int model : {TAXI, POLICE, AMBULANCE, TRUCK}) {
        const auto [usual, usual_up] = drive(model, {}, 27);
        const auto [half, half_up] = drive(model, {.grip = 2}, 27);
        const auto [wide, wide_up] = drive(model, {.grip = 0.5f}, 20);
        const auto [most, most_up] = drive(model, {.grip = 5, .steering = 2, .power = 10, .braking = 5, .top_speed = 2}, 27);
        worst = std::max(worst, std::fabs(half / usual - 0.5f));
        lowest = std::min({lowest, usual_up, half_up, wide_up, most_up});
        expect(most < half && wide > usual * 0.9f, "the more grip, the smaller the circle");
    }
    check(worst < 0.02f, "with twice the grip a car turns in half the circle, " + dec(worst * 100) + "% off at most");
    check(lowest > 0.95f, "and stands on its wheels, also with the most of everything");
    Vehicle fast;
    fast.values = {.power = 2, .top_speed = 1.5f};
    check(tuningOf(fast).fastest == 90 && tuningOf(fast).acceleration == 10 && tuningOf(fast).grip == tuningOf(Vehicle()).grip, "each value changes its own number");
}

}  // namespace

int main(int argument_count, char** arguments) {
    startTests(argument_count, arguments);
    if (std::string(TEST_ROM).empty()) {
        std::puts("skipped: no ROM");
        return finishTest("car_physics_test");
    }
    std::optional<Assets> assets = loadAssets(readWholeFile(TEST_ROM));
    expect(assets.has_value(), "the ROM gives its assets");
    if (assets) {
        const Content content = raceContent(*assets);
        const WorldMap level = groundLike(assets->world, [](float) { return LEVEL; });
        testValues(content, level);
        testLevelRoad(content, level);
        testEveryModel(content, level);
        testSurfaces(content, assets->world);
        testSoftGround(content, assets->world);
        testRidge(content, assets->world);
        testHill(content, assets->world);
        testJump(content, assets->world);
        testFall(content, assets->world);
        testUpright(content, level);
        testWall(content, level);
        testPutBeside(content, level);
        testRest(content, level);
        testPlacedObjects(content, level);
        testCrashes(content, level);
        testTraffic(content, level);
        testBikes(content, assets->world);
        testDrawnRoads(*assets, content);
        testHandbrake(content, level);
        testWildly(content, assets->world);
        measureCost(content, level);
        testHostile(content, assets->world);
    }
    return finishTest("car_physics_test");
}
