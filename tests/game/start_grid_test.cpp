// Many more riders than the original's 14 start on every track: all of them stand on the road to the start, however it
// bends and whatever is above it, and the first 14 stand where the original has them.
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <format>
#include <limits>
#include <string>
#include <thread>
#include <vector>

#include "../assets/read_file.hpp"
#include "../check_test.hpp"
#include "game/core/angles.hpp"
#include "game/race/bezier2.hpp"
#include "game/race/race.hpp"
#include "game/race/race_content.hpp"
#include "game/race/race_step.hpp"

namespace {

constexpr int RIDERS = 64;
constexpr int ROW = 3;
constexpr int ORIGINAL_SLOTS = 14;
constexpr int FROM_BACK = 5;

float distance(const Vec2f& a, const Vec2f& b) { return std::hypot(a.x - b.x, a.y - b.y); }

float distanceToRoad(const RoadNetwork& roads, const Vec2f& place) {
    constexpr int PARTS = 20;
    float nearest = std::numeric_limits<float>::max();
    for (std::size_t i = 1; i + 2 < roads.nodes.size(); i++) {
        const RoadNode* const node = &roads.nodes[i];
        if (node->type != RoadNodeType::POINT && node->type != RoadNodeType::ROAD_START) {
            continue;
        }
        const Bezier2 curve = {{node[0].x, node[0].y}, {node[2].x, node[2].y}, {node[1].x, node[1].y}};
        for (int part = 0; part <= PARTS; part++) {
            nearest = std::min(nearest, distance(RR_bezier2Point(curve, static_cast<float>(part) / PARTS), place));
        }
    }
    return nearest;
}

// What is wrong on this track, or nothing.
std::string checkTrack(const Assets& assets, const Content& content, const TextId& track, const std::vector<NewRider>& riders) {
    constexpr float MOST_FROM_MIDDLE = 10;
    constexpr float MOST_CLIMB = 2;  // from one row to the next
    constexpr float LEAST_APART = 1.5f;
    std::string wrong;
    World world;
    world.content = content;
    if (!startRace(world, track, riders)) {
        return " no race";
    }
    const TrackPath& path = *content.tracks.find(track)->path;
    for (int slot = 0; slot < ORIGINAL_SLOTS; slot++) {
        const Vec2f offset = RR_vec2Rotate({static_cast<float>(slot / ROW) * -7.0f, 2.5f - static_cast<float>(slot % ROW) * 2.5f}, path.start_place.heading);
        if (distance(gridPlace(path, slot).place, RR_vec2Add({path.start_place.x, path.start_place.y}, offset)) > 0) {
            wrong += std::format(" slot {} isn't the original's;", slot);
        }
    }
    const std::vector<RiderInput> inputs(riders.size());
    std::vector<RideEvent> events;
    stepRace(world, assets.world, inputs, events);

    std::vector<Vec3f> places(riders.size());
    for (const auto [id, rider] : world.riders) {
        const int slot = rider.order >= FROM_BACK ? rider.order - FROM_BACK : RIDERS - 1 - rider.order;
        places[static_cast<std::size_t>(slot)] = rider.machine.body.pos;
        if (rider.machine.off_world) {
            wrong += std::format(" no ground at slot {};", slot);
        }
    }
    // Where the road to the start begins, the rows behind that can only go straight on.
    const int rows_on_road = TrackPath::ORIGINAL_ROWS + static_cast<int>(path.start_rows.size());
    for (int slot = 0; slot < RIDERS; slot++) {
        const Vec3f& place = places[static_cast<std::size_t>(slot)];
        const float from_middle = distanceToRoad(assets.world.roads, RR_vec3ToVec2(place));
        if (slot / ROW < rows_on_road && from_middle > MOST_FROM_MIDDLE) {
            wrong += std::format(" slot {} is {:.0f} m from the road's middle;", slot, from_middle);
        }
        if (slot >= ROW && std::fabs(place.z - places[static_cast<std::size_t>(slot - ROW)].z) > MOST_CLIMB) {
            wrong += std::format(" slot {} is at height {:.0f}, the one before it at {:.0f};", slot, place.z, places[static_cast<std::size_t>(slot - ROW)].z);
        }
        for (int other = 0; other < slot; other++) {
            if (distance(RR_vec3ToVec2(place), RR_vec3ToVec2(places[static_cast<std::size_t>(other)])) < LEAST_APART) {
                wrong += std::format(" slots {} and {} touch;", other, slot);
            }
        }
    }
    return wrong;
}

}  // namespace

int main(int argc, char** argv) {
    const std::string rom = argc > 1 ? argv[1] : TEST_ROM;
    if (rom.empty()) {
        std::puts("skipped: no ROM");
        return finishTest("start_grid_test");
    }
    const std::optional<Assets> assets = loadAssets(readWholeFile(rom));
    expect(assets.has_value(), "the ROM gives its assets");
    if (!assets) {
        return finishTest("start_grid_test");
    }
    const Content content = raceContent(*assets);
    const TextId bike = *TextId::parse("base:bike_dumoto_500");
    const std::vector<NewRider> riders(RIDERS, NewRider{"Rider", bike, RiderControl::COMPUTER});
    std::vector<TextId> tracks;
    for (const auto& [id, kind] : content.tracks) {
        tracks.push_back(id);
    }
    std::vector<std::string> wrong(tracks.size());
    std::atomic<std::size_t> next = 0;
    {
        std::vector<std::jthread> threads;
        for (unsigned i = 0; i < std::clamp(std::thread::hardware_concurrency(), 1u, 8u); i++) {
            threads.emplace_back([&] {
                for (std::size_t track = next++; track < tracks.size(); track = next++) {
                    wrong[track] = checkTrack(*assets, content, tracks[track], riders);
                }
            });
        }
    }
    expect(!tracks.empty(), "there are tracks");
    for (std::size_t i = 0; i < tracks.size(); i++) {
        expect(wrong[i].empty(), (tracks[i].text() + ": 64 riders stand on the road to the start" + wrong[i]).c_str());
    }
    return finishTest("start_grid_test");
}
