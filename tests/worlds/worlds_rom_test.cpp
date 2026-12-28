// Roads and props in the real world, which has hills, bridges, tunnels and the sea.
#include <chrono>
#include <cmath>

#include "../assets/read_file.hpp"
#include "../check_test.hpp"
#include "assets/assets.hpp"
#include "game/race/race_content.hpp"
#include "game/race/track_path.hpp"
#include "road_checks.hpp"
#include "worlds/added_world.hpp"
#include "worlds/road_ground.hpp"
#include "worlds/world_rays.hpp"

namespace {

using Clock = std::chrono::steady_clock;
double msSince(Clock::time_point start) { return std::chrono::duration<double, std::milli>(Clock::now() - start).count(); }

// Beside the way of an original track, over it and back again.
WorldRoad roadBeside(const WorldMap& map, const TrackPath& path, float from, float length) {
    constexpr float EVERY = 60, ASIDE = 45;
    WorldRoad road;
    road.name = "Test";
    road.is_race = true;
    int number = 0;
    for (float dist = from; dist < from + length; dist += EVERY, number++) {
        int node = 0;
        float t = 0;
        RR_pathPlaceAt(path, dist, 0, node, t);
        const Vec2f middle = RR_bezier2Point(path.nodeCurve(node), t), left = RR_bezier2Normal(path.nodeCurve(node), t);
        const float out = ASIDE * static_cast<float>(number % 5 - 2) / 2;
        const Vec2f place = {middle.x + left.x * out, middle.y + left.y * out};
        const std::optional<GroundSample> ground = groundNear(map, place.x, place.y, number == 0 ? 1000 : road.points.back().position.z);
        if (ground) {
            road.points.push_back({{place.x, place.y, ground->height}, 0});
        }
    }
    return road;
}

}  // namespace

int main() {
    if (std::string(TEST_ROM).empty()) {
        std::printf("skipped: no ROM\n");
        return 0;
    }
    std::optional<Assets> assets = loadAssets(readWholeFile(TEST_ROM));
    if (!assets) {
        std::printf("skipped: no ROM\n");
        return 0;
    }
    const WorldMap original = assets->world;
    const Content content = raceContent(*assets);
    const Ground ground = {assets->world, assets->ride_tuning.surfaces};
    int tested = 0;
    for (const char* const name : {"base:track_milk_run", "base:track_coastal_tour", "base:track_cliffs_of_insanity", "base:track_downtown", "base:track_country_express", "base:track_marathon"}) {
        const TrackKind* const kind = content.tracks.find(*TextId::parse(name));
        if (kind == nullptr) {
            continue;
        }
        tested++;
        WorldFile file;
        file.roads.push_back(roadBeside(original, *kind->path, kind->path->path_length * 0.3f, 1500));
        const Clock::time_point start = Clock::now();
        AddedWorlds added = addWorlds(assets->world, assets->tracks, std::vector<ModWorld>{{"my_world", file, 1, {}}});
        const double ms = msSince(start);
        const RoadShape shape = shapeRoad(original, file.roads.front());
        std::printf("%s: %.0f m, %zu sections, %zu cells changed in %.0f ms\n", name, shape.length, shape.sections.size(), added.cells_before.size(), ms);
        const RoadResult rolled = rollOver(ground, shape, 0.5f);
        expect(rolled.gaps == 0, "no gaps in the ground");
        expect(rolled.along_road > 0.98f && rolled.not_on_road * 50 <= rolled.sections, "one is on the road");
        // Beside the road all sorts of things stand and end.
        expect(rolled.bumps * 25 <= rolled.sections, "hardly any great bumps");
        const Content with_road = raceContent(*assets);
        const TrackKind* const race = with_road.tracks.find(trackIdOf("my_world", 0));
        expect(race != nullptr && race->path && race->name_key == "Test", "it is a track");
        removeWorlds(assets->world, assets->tracks, added);
    }
    expect(tested == 6, "all of these tracks");
    expect(std::ranges::equal(assets->world.cells, original.cells, isSameCell) && raceContent(*assets).tracks.size() == content.tracks.size(), "afterwards the world is the original's");

    // The editor's rays.
    const TrackPlace place = content.tracks.find(*TextId::parse("base:track_milk_run"))->path->start_place;
    const std::optional<WorldHit> stands = standsOn(original, place.x, place.y, 1000);
    const std::optional<GroundSample> physics = stands ? groundNear(original, place.x, place.y, stands->position.z) : std::nullopt;
    expect(stands && physics && std::fabs(stands->position.z - physics->height) < 0.3f, "what is drawn is where the physics has it");
    const Clock::time_point start = Clock::now();
    Vec3f way = {0.6f, 0.5f, -0.3f};
    RR_vec3Normalize(way);
    const std::optional<WorldHit> met = meetWorld(original, {place.x, place.y, stands ? stands->position.z + 50 : 50}, way);
    std::printf("      a ray takes %.2f ms\n", msSince(start));
    expect(met && met->distance > 1 && RR_vec3Dot(met->normal, way) < 0, "a ray meets the ground from the front");
    return finishTest("worlds_rom_test");
}
