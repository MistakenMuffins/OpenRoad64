// Roads and props in the real world, which has hills, bridges, tunnels and the sea.
#include <chrono>
#include <cmath>

#include "../assets/read_file.hpp"
#include "../check_test.hpp"
#include "assets/assets.hpp"
#include "game/race/race_content.hpp"
#include "game/race/race_step.hpp"
#include "game/race/track_path.hpp"
#include "road_checks.hpp"
#include "worlds/added_world.hpp"
#include "worlds/road_ground.hpp"
#include "worlds/road_mouth.hpp"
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

struct HookPlace {
    const char* what;
    Vec3f place;
    RoadLook look;  // of the game's road there
};
constexpr HookPlace HOOK_PLACES[] = {{"a country road", {6404.28f, 5368.57f, 431.59f}, RoadLook::TWO_LANES_DASHED},
                                     {"another one", {2532.01f, 6078.57f, 167.76f}, RoadLook::TWO_LANES},
                                     {"a city street", {1712.8f, -3193.52f, 47.98f}, RoadLook::FIVE_LANE_STREET},
                                     {"a highway", {-4507.35f, -3116.52f, 68.75f}, RoadLook::SIX_LANE_STREET},
                                     {"a dirt road", {6624.02f, 3348.37f, 313.71f}, RoadLook::DIRT}};

// Straight on from the edge. Seen from it, `dist` ahead and `left` to the side.
Vec2f placeFrom(const RoadMouth& mouth, float dist, float left) {
    return {mouth.place.x + mouth.out.x * dist - mouth.out.y * left, mouth.place.y + mouth.out.y * dist + mouth.out.x * left};
}

std::optional<WorldRoad> roadFrom(const WorldMap& map, const HookPlace& at) {
    const std::optional<RoadEdge> edge = edgeOfGame(map, at.place, 20);
    const std::optional<MouthPlan> plan = edge ? possibleMouth(map, *edge, edge->width / 2) : std::nullopt;
    if (!plan) {
        return std::nullopt;
    }
    WorldRoad road;
    road.name = at.what;
    road.look = edge->look;
    road.width = std::min(edge->width, WorldRoad::WIDEST);
    road.start_hook = RoadHook();
    for (const float dist : {0.0f, 80.0f, 160.0f}) {
        const Vec2f place = {plan->place().x + plan->out().x * dist, plan->place().y + plan->out().y * dist};
        const std::optional<GroundSample> ground = groundNear(map, place.x, place.y, at.place.z);
        road.points.push_back({{place.x, place.y, ground ? ground->height : at.place.z}, 0});
    }
    return road;
}

// One bike with full throttle over the place where the roads meet. How long it is in the air, or nothing if it crashes.
std::optional<float> rideOver(const Assets& assets, const Content& content, const Vec2f& from, float height, const Vec2f& way, float length) {
    constexpr float SPEED = 40;  // metres a second
    World world;
    world.content = content;
    if (!startRace(world, *TextId::parse("base:track_milk_run"), std::vector<NewRider>{{"A", content.bikes.begin()->id, RiderControl::PLAYER}})) {
        return std::nullopt;
    }
    std::vector<RideEvent> events;
    std::vector<RiderInput> inputs(1);
    for (int step = 0; step < 25 * 15; step++) {  // until it has begun
        stepRace(world, assets.world, inputs, events);
    }
    Bike& bike = (*world.riders.begin()).value.machine;
    {
        const ConsoleFloats float_mode;
        const Ride ride(world, assets.world, makeStepLength(world.rules.stepSeconds()), events);
        RR_bikePlace(ride, bike, from, std::atan2(way.y, way.x), SPEED, height + 1);
    }
    inputs[0].throttle = 255;
    float in_air = 0;
    for (float dist = 0; dist < length; dist += SPEED * world.rules.stepSeconds()) {
        stepRace(world, assets.world, inputs, events);
        in_air = std::max(in_air, bike.airborne_timer);
        if (bike.tumbling || bike.off_world) {
            return std::nullopt;
        }
    }
    return in_air;
}

void testHooks(Assets& assets) {
    const WorldMap original = assets.world;
    const Content content = raceContent(assets);
    const Ground ground = {assets.world, assets.ride_tuning.surfaces};
    for (const HookPlace& at : HOOK_PLACES) {
        const std::optional<WorldRoad> road = roadFrom(original, at);
        expect(road && road->look == at.look, at.what);
        if (!road) {
            continue;
        }
        // And another one from its side.
        WorldFile file;
        WorldRoad second = *road;
        second.name = "Second";
        const Vec3f middle = road->points[1].position;
        const Vec2f along = {road->points[1].position.x - road->points[0].position.x, road->points[1].position.y - road->points[0].position.y};
        second.start_hook->road = road->name;
        second.points = {{{middle.x - along.y * 0.05f, middle.y + along.x * 0.05f, middle.z}, 0}, {{middle.x - along.y, middle.y + along.x, middle.z}, 0}};
        file.roads = {second, *road};
        std::vector<std::string> problems;
        const std::optional<WorldFile> read = readWorld(writeWorld(file), problems);
        expect(read && writeWorld(*read) == writeWorld(file) && read->roads[0].start_hook && read->roads[0].start_hook->road == at.what && read->roads[1].look == at.look, "its hook and its look are in the file");
        AddedWorlds added = addWorlds(assets.world, assets.tracks, std::vector<ModWorld>{{"my_world", file, 1, {}}});
        expect(added.laid.size() == 2 && added.laid[0].shape->start_mouth && added.laid[1].shape->start_mouth && added.laid[1].name == "Second", "it leaves the old road, and the other one leaves it");
        for (const LaidRoad& laid : added.laid) {
            if (!laid.shape->start_mouth) {
                continue;
            }
            const RoadMouth& mouth = *laid.shape->start_mouth;
            const RoadShape& shape = *laid.shape;
            RollResult worst;
            float off_road = 0;
            for (const float part : {-0.9f, -0.5f, 0.0f, 0.5f, 0.9f}) {
                const Vec2f a = placeFrom(mouth, -4, part * shape.half_width), b = placeFrom(mouth, mouth.depth + 12, part * shape.half_width);
                const float height = mouth.rows.front().across[mouth.rows.front().across.size() / 2].z;
                for (const auto& [from, to] : {std::pair(a, b), std::pair(b, a)}) {
                    const std::optional<GroundSample> beginning = groundNear(assets.world, from.x, from.y, height);
                    const RollResult rolled = roll(ground, from, to, beginning ? beginning->height : height, 0.05f);
                    worst.gaps += rolled.gaps;
                    worst.bumps += rolled.bumps;
                    worst.highest_bump = std::max(worst.highest_bump, rolled.highest_bump);
                    off_road = std::max(off_road, 1 - rolled.road_part);
                }
            }
            std::printf("      from %s: %d gaps, in 5 cm it goes up or down %.3f m at most\n", laid.name == "Second" ? "the new road" : at.what, worst.gaps, worst.highest_bump);
            expect(worst.gaps == 0 && worst.bumps == 0, "one rolls over the old road's edge without a step or a gap");
            expect(shape.surface == Surface::DIRT_ROAD || off_road < 0.001f, "and is on a road all the time");
        }
        const RoadMouth& mouth = *added.laid[0].shape->start_mouth;
        const float height = mouth.rows.front().across.front().z;
        const std::optional<float> away = rideOver(assets, content, placeFrom(mouth, -5, 0), height, mouth.out, 70);
        const std::optional<float> back = rideOver(assets, content, placeFrom(mouth, 70, 0), groundNear(assets.world, placeFrom(mouth, 70, 0).x, placeFrom(mouth, 70, 0).y, height)->height, {-mouth.out.x, -mouth.out.y}, 72);
        std::printf("      at full speed: %.2f s in the air away from it, %.2f s towards it\n", away.value_or(-1), back.value_or(-1));
        expect(away && back, "nobody crashes there");
        removeWorlds(assets.world, assets.tracks, added);
    }
    WorldFile lost;
    lost.roads.push_back(*roadFrom(original, HOOK_PLACES[0]));
    lost.roads[0].start_hook->road = "Gone";
    AddedWorlds added = addWorlds(assets.world, assets.tracks, std::vector<ModWorld>{{"my_world", lost, 1, {}}});
    expect(added.laid.size() == 1 && !added.laid[0].shape->start_mouth, "without the other road its end is free");
    removeWorlds(assets.world, assets.tracks, added);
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

    testHooks(*assets);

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
