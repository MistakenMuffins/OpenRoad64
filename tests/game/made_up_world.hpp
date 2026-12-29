// A small world for tests that need no ROM: a straight road over flat land to the north, with a hill now and then to
// jump over, and bikes to ride there. Every number is made up.
#pragma once

#include <cmath>
#include <initializer_list>
#include <string>

#include "game/core/float_mode.hpp"
#include "game/physics/ground.hpp"
#include "game/race/road_map.hpp"
#include "game/race/track_path.hpp"
#include "game/world.hpp"

inline const TextId SPORT_BIKE = *TextId::parse("base:bike_dumoto_500");
inline const TextId CRUISER = *TextId::parse("base:bike_rattler_600");
inline const TextId LONG_TRACK = *TextId::parse("base:long");    // 3.6 km
inline const TextId SHORT_TRACK = *TextId::parse("base:short");  // 0.8 km

namespace made_up {

constexpr int WIDTH = 32;        // cells
constexpr int CELL_METRES = 128;
constexpr float ROAD_X = 64;     // the middle of a column of cells
constexpr float SOUTH_END = -2000, NORTH_END = 2000;
constexpr float NORTH = 1.5707964f;

inline float hillHeight(float y) {
    constexpr float EVERY = 512, LENGTH = 48, HEIGHT = 2.5f;
    const float along = std::fmod(y - SOUTH_END, EVERY) - EVERY / 2;
    return std::fabs(along) < LENGTH / 2 ? HEIGHT * (1 - std::fabs(along) / (LENGTH / 2)) : 0;
}

// Eight rows of three strips: grass, road, grass.
inline WorldCell makeCell(const Vec3f& middle) {
    constexpr int ROWS = WorldCell::SQUARES;
    constexpr std::int16_t EDGES[] = {-256, -28, 28, 256};
    WorldCell cell;
    cell.exists = true;
    cell.area = 0;
    cell.middle = middle;
    for (int row = 0; row <= ROWS; row++) {
        const int y = row * 64 - 256;
        const float z = hillHeight(middle.y + static_cast<float>(y) / GROUND_UNITS_PER_METRE);
        for (const std::int16_t x : EDGES) {
            cell.ground_corners.push_back({x, static_cast<std::int16_t>(y), static_cast<std::int16_t>(z * 8), {128, 128, 128}});
        }
    }
    const auto addStrips = [&](Surface surface, std::initializer_list<std::uint32_t> strips) {
        const auto first = static_cast<std::uint32_t>(cell.ground_triangles.size());
        for (std::uint32_t row = 0; row < ROWS; row++) {
            for (const std::uint32_t strip : strips) {
                const std::uint32_t corner = row * 4 + strip;
                cell.ground_triangles.push_back({corner, corner + 4, corner + 5});
                cell.ground_triangles.push_back({corner, corner + 5, corner + 1});
            }
        }
        cell.ground_groups.push_back({surface, first, static_cast<std::uint32_t>(cell.ground_triangles.size()) - first});
    };
    addStrips(Surface::ROAD, {1});
    addStrips(Surface::GRASS, {0, 2});
    CellSquare square;
    square.ground = {0, 2};
    cell.squares.assign(ROWS * ROWS, square);
    return cell;
}

inline WorldMap makeMap() {
    WorldMap map;
    map.width = WIDTH;
    map.cell_size = CELL_METRES * GROUND_UNITS_PER_METRE;
    map.cells.resize(WIDTH * WIDTH);
    for (int x = WIDTH / 2 - 1; x <= WIDTH / 2 + 1; x++) {
        for (int y = 0; y < WIDTH; y++) {
            map.cells[x * WIDTH + y] = makeCell({(x - WIDTH / 2 + 0.5f) * CELL_METRES, (y - WIDTH / 2 + 0.5f) * CELL_METRES, 0});
        }
    }
    constexpr int NODES = 200;
    for (int i = 0; i <= NODES; i++) {
        RoadNode node;
        node.type = i % 2 == 0 ? RoadNodeType::POINT : RoadNodeType::CONTROL_POINT;
        node.left_width = node.right_width = 45;
        node.left_shoulder = node.right_shoulder = 10 | 3 << 5;
        node.x = ROAD_X;
        node.y = SOUTH_END + static_cast<float>(i) * (NORTH_END - SOUTH_END) / NODES;
        map.roads.nodes.push_back(node);
    }
    map.roads.ends = {0, NODES};
    map.object_kinds.resize(1000);  // the start and finish signs name some
    return map;
}

inline BikeTuning makeBike(bool is_cruiser) {
    BikeTuning tuning;
    BikeParams& bike = tuning.bike;
    bike.max_rpm = 11000;
    bike.peak_rpm = 8000;
    bike.max_torque = is_cruiser ? 95.0f : 80.0f;
    bike.idle_torque = 50;
    bike.redline_torque = 60;
    bike.max_braking_torque = 900;
    bike.max_braking_time = 0.3f;
    bike.cg_height = 0.6f;
    bike.nose_height = 0.3f;
    bike.tail_height = 0.25f;
    bike.nose_radius = 0.3f;
    bike.tail_radius = 0.3f;
    bike.wheelbase = is_cruiser ? 1.7f : 1.4f;
    bike.rider_x = -0.2f;
    bike.rider_height = 0.4f;
    bike.reduction = 5;
    bike.min_gear = 1;
    bike.max_gear = 6;
    bike.gear_ratio = {2.5f, 2.6f, 1.9f, 1.5f, 1.25f, 1.1f, 1};
    bike.wheelie_spring = 400;
    bike.wheelie_angle = 0.7f;
    bike.stoppie_spring = 400;
    bike.stoppie_angle = 0.4f;
    bike.air_roll_spring = 100;
    bike.air_pitch_spring = 100;
    bike.air_yaw_spring = 100;
    bike.max_slide_time = 1.5f;
    BodyParams& body = tuning.body;
    body.mass = 280;
    body.radius = 0.4f;
    body.max_radius = 1.2f;
    body.inertia = {25, 60, 65};
    body.inv_inertia = {1 / 25.0f, 1 / 60.0f, 1 / 65.0f};
    body.friction_kind = FrictionKind::MACHINE;
    body.drag_scale = 1;
    body.sphere_count = 3;
    for (int i = 0; i < 3; i++) {
        body.spheres[static_cast<std::size_t>(i)] = {{static_cast<float>(i - 1) * 0.7f, 0, 0}, 0.4f};
    }
    tuning.is_cruiser = is_cruiser;
    tuning.gang = is_cruiser ? Gang::RUMBLERS : Gang::THRASHERS;
    return tuning;
}

// Two characters for each gang.
inline RiderTables makeRiders() {
    const auto id = [](const char* kind, int number) { return *TextId::parse(std::string("base:") + kind + std::to_string(number)); };
    RiderTables riders;
    for (int i = 0; i < 2; i++) {
        DriveStyle drive;
        drive.corner_grip = i == 0 ? 0.9f : 0.8f;
        drive.brake_grip = 0.8f;
        riders.drive_styles.add(id("drive_", i), drive);
        riders.fight_styles.add(id("fight_", i), {});
        PaceStyle pace;
        pace.throttle = i == 0 ? 1.0f : 0.8f;
        riders.pace_styles.add(id("pace_", i), pace);
    }
    for (int i = 0; i < 4; i++) {
        const Gang gang = i < 2 ? Gang::THRASHERS : Gang::RUMBLERS;
        const std::string name = "Computer " + std::to_string(i + 1);
        riders.profiles.add(id("rider_", i), {.names = {name, name + "b"}, .level = RaceLevel::LEVEL_1, .gang = gang,
                                              .bike = gang == Gang::RUMBLERS ? CRUISER : SPORT_BIKE, .skin = i,
                                              .drive = id("drive_", i % 2), .fight = id("fight_", i % 2), .pace = id("pace_", i % 2)});
    }
    for (std::array<Gang, RiderTables::GROUP_COUNT>& order : riders.gang_order) {
        order = {Gang::THRASHERS, Gang::RUMBLERS, Gang::UNKNOWN, Gang::THRASHERS_2, Gang::RUMBLERS_2, Gang::UNKNOWN, Gang::COPS, Gang::NONE};
    }
    return riders;
}

inline RideTuning makeRideTuning() {
    RideTuning tuning;
    tuning.gravity = 10;
    tuning.air_gravity = 10;
    tuning.drag = 0.5f;
    tuning.drag_sq = 0.4f;
    for (Friction& friction : tuning.friction) {
        friction = {1.1f, 0.8f};
    }
    for (SurfaceTuning& surface : tuning.surfaces) {
        surface = {{1, 1}, 0.01f, 0, 0.2f};
    }
    tuning.surfaces[Surface::GRASS].roll_drag = 0.05f;
    for (LevelTuning& level : tuning.levels) {
        level = {100, 1, 0.3f, 1, 10, FrictionKind::TIRE_3, 1, 60, 200, {}};
        level.first_weapon[SeatKind::SPORT] = level.first_weapon[SeatKind::CRUISER] = Weapon::HANDS;
    }
    for (const SeatKind seat : {SeatKind::SPORT, SeatKind::CRUISER}) {
        for (AttackMoveTuning& move : tuning.attack_moves[seat]) {
            move = {.speed = 1.5f, .windup_end = 0.3f, .hold_time = 0.3f, .next_from = 0.8f, .hit_start = 0.5f, .hit_end = 0.6f, .can_hold = true,
                    .reach = {0.2f, 0.4f, 0.3f}, .angle_start = 0.5f, .angle_end = -0.2f, .radius = 0.3f, .hits_rider = true};
        }
        tuning.attack_moves[seat][AttackMove::PUNCH].tap = AttackMove::PUNCH_TAP;
        tuning.attack_moves[seat][AttackMove::PUNCH_TAP].can_hold = false;
    }
    for (WeaponTuning& weapon : tuning.weapons) {
        weapon = {400, 30};
    }
    return tuning;
}

inline std::shared_ptr<const TrackPath> makePath(const WorldMap& map, const RideTuning& tuning, float start, float finish) {
    const ConsoleFloats float_mode;
    Track track;
    track.start = {ROAD_X, start, NORTH};
    track.finish = {ROAD_X, finish, NORTH};
    return buildTrackPath(track, {map, tuning.surfaces});
}

}  // namespace made_up

inline const WorldMap& madeUpMap() {
    static const WorldMap s_map = made_up::makeMap();
    return s_map;
}

inline const Content& madeUpContent() {
    static const Content s_content = [] {
        Content content;
        content.ride_tuning = made_up::makeRideTuning();
        content.riders = made_up::makeRiders();
        content.bikes.add(SPORT_BIKE, {"bike.sport", made_up::makeBike(false), {}});
        content.bikes.add(CRUISER, {"bike.cruiser", made_up::makeBike(true), {}});
        const RoadNetwork* const roads[] = {&madeUpMap().roads};
        content.road_map = std::make_shared<const RoadMap>(roads);
        content.tracks.add(LONG_TRACK, {"track.long", made_up::makePath(madeUpMap(), content.ride_tuning, -1850, 1750)});
        content.tracks.add(SHORT_TRACK, {"track.short", made_up::makePath(madeUpMap(), content.ride_tuning, -1850, -1050)});
        return content;
    }();
    return s_content;
}
