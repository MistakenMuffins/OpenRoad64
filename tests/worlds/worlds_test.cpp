// world.json, and what it adds to a made-up world: props that one crashes into, and roads that one can ride on and race over.
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <set>

#include "../check_test.hpp"
#include "../game/made_up_world.hpp"
#include "game/race/race_step.hpp"
#include "game/riders/pick.hpp"
#include "road_checks.hpp"
#include "worlds/added_world.hpp"
#include "worlds/road_ground.hpp"
#include "worlds/world_edit.hpp"

namespace {

const TextId CRATE = *TextId::parse("base:model_crate"), POST = *TextId::parse("base:model_post"), TREE = *TextId::parse("base:model_tree");

WorldMap makeMap() {
    WorldMap map = madeUpMap();
    map.object_kinds[3] = {.model = CRATE, .group = ObjectGroup::ROADSIDE, .is_box = true, .width_cm = 200, .depth_cm = 100, .height_cm = 150};
    map.object_kinds[4] = {.model = POST, .group = ObjectGroup::SIGNS, .width_cm = 40, .height_cm = 300};
    map.object_kinds[5] = {.model = TREE, .group = ObjectGroup::TREES, .width_cm = 60, .height_cm = 900};
    return map;
}

WorldRoad makeRoad(std::initializer_list<Vec2f> places, bool is_loop = false) {
    WorldRoad road;
    road.name = "New road";
    road.is_race = true;
    road.is_loop = is_loop;
    for (const Vec2f& place : places) {
        road.points.push_back({{place.x, place.y, made_up::hillHeight(place.y)}, 0});
    }
    return road;
}

void testFile() {
    WorldFile world;
    world.props.push_back({CRATE, {1.25f, -200.125f, 3}, {0, 0, 90}, {1, 2, 0.5f}});
    world.props.push_back({TREE, {5, 6, 7}, {}, {1, 1, 1}});
    WorldRoad road = makeRoad({{0, 0}, {100, 50}, {200, 0}}, true);
    road.points[1].lift = 4.5f;
    road.width = 9;
    road.color = {1, 2, 255};
    road.middle = MiddleLine::DOUBLE;
    road.has_edge_lines = false;
    world.roads.push_back(road);
    const std::string text = writeWorld(world);
    std::string error;
    const std::optional<WorldFile> read = readWorld(text, error);
    expect(read && writeWorld(*read) == text, "a world.json is read as it was written");
    expect(read && read->props.size() == 2 && read->props[0].scale.y == 2 && read->props[0].turn.z == 90 && read->props[1].model == TREE, "its props");
    expect(read && read->roads.size() == 1 && read->roads[0].points[1].lift == 4.5f && read->roads[0].is_loop && read->roads[0].color.blue == 255 && read->roads[0].middle == MiddleLine::DOUBLE,
           "its roads");
    const std::optional<WorldFile> empty = readWorld("{}", error);
    expect(empty && empty->isEmpty(), "an empty one");
    for (const char* const wrong : {"[]", "{\"prop\": []}", "{\"props\": [{\"model\": \"base:model_crate\"}]}", "{\"props\": [{\"model\": \"../x\", \"place\": [0, 0, 0]}]}",
                                    "{\"props\": [{\"model\": \"base:model_crate\", \"place\": [0, 0]}]}", "{\"props\": [{\"model\": \"base:model_crate\", \"place\": [0, 0, 1e30]}]}",
                                    "{\"props\": [{\"model\": \"base:model_crate\", \"place\": [0, 0, 0], \"scale\": [0, 1, 1]}]}", "{\"roads\": [{\"points\": []}]}",
                                    "{\"roads\": [{\"name\": \"A\", \"points\": [[1, 2]]}]}", "{\"roads\": [{\"name\": \"A\", \"points\": [], \"width\": 500}]}",
                                    "{\"roads\": [{\"name\": \"A\", \"points\": [], \"color\": \"red\"}]}", "{\"roads\": [{\"name\": \"A\", \"points\": [], \"middle\": \"no\"}]}"}) {
        error.clear();
        const bool is_refused = !readWorld(wrong, error) && !error.empty();
        std::printf("      %s\n", error.c_str());
        expect(is_refused, "a wrong one is refused");
    }
    WorldProp prop;
    prop.setRotation(RR_eulerToQuat({0, 0, 1}));
    expect(std::fabs(prop.turn.z - 57.3f) < 0.1f && prop.turn.x == 0 && prop.turn.y == 0, "a rotation becomes degrees");
}

std::size_t countOf(const WorldCell& cell, const TextId& model) {
    std::set<std::uint32_t> numbers;
    for (const CellSquare& square : cell.squares) {
        for (std::uint32_t i = 0; i < square.scenery.count; i++) {
            const std::uint32_t number = cell.scenery_numbers[square.scenery.first + i];
            if (cell.scenery[number].model == model) {
                numbers.insert(number);
            }
        }
    }
    return numbers.size();
}

void testProps() {
    WorldMap map = makeMap();
    ContentList<Track> tracks;
    WorldFile file;
    file.props.push_back({CRATE, {130, 1, 0}, {0, 0, 45}, {3, 2, 1}});  // near the border of four cells
    file.props.push_back({POST, {60, 100, 0}, {}, {2, 5, 1.5f}});
    file.props.push_back({*TextId::parse("base:model_unknown"), {60, 100, 0}, {}, {1, 1, 1}});
    file.props.push_back({POST, {5000, 100, 0}, {}, {1, 1, 1}});
    AddedWorlds added = addWorlds(map, tracks, std::vector<ModWorld>{{"my_world", file, 77}});
    expect(added.checksum != 0 && added.roads.empty() && !added.tracks_before, "props are added");
    std::size_t here = 0, in_all = 0;
    for (const WorldCell& cell : map.cells) {
        for (const SceneryItem& item : cell.scenery) {
            here += item.model == CRATE && item.is_here ? 1 : 0;
        }
        in_all += countOf(cell, CRATE);
    }
    expect(here == 1 && in_all == 4, "one that reaches into four cells is in the lists of all, and drawn once");
    const SquarePlace place = *squareAt(map, 60, 100);
    const auto post = std::ranges::find(map.cells[place.cell].scenery, POST, &SceneryItem::model);
    expect(post != map.cells[place.cell].scenery.end() && post->scale.y == 2 && post->height == 4.5f, "a post stays round, and is as high as it looks");
    removeWorlds(map, tracks, added);
    const WorldMap before = makeMap();
    expect(std::ranges::equal(map.cells, before.cells, isSameCell) && added.checksum == 0, "and all is as before without them");
}

void addTrack(World& world, const WorldMap& map, const TextId& id, const Track& track) {
    const ConsoleFloats float_mode;
    world.content.tracks.add(id, {track.title, buildTrackPath(track, {map, world.content.ride_tuning.surfaces})});
}

struct RideResult {
    bool all_finished = false;
    double on_road = 0;  // of the time
};

// Six computer riders.
RideResult ride(World& world, const WorldMap& map, const TextId& id) {
    world.rules.computer_riders.count = 6;
    world.random.seed = 4;
    startRace(world, id, {});
    addComputerRiders(world);
    std::vector<RideEvent> events;
    const std::vector<RiderInput> inputs(world.riders.size());
    std::size_t on_road = 0, all = 0, finished = 0;
    for (int step = 0; step < 25 * 400 && finished < world.riders.size(); step++) {
        stepRace(world, map, inputs, events);
        finished = 0;
        for (const auto [number, rider] : world.riders) {
            finished += rider.info.finished ? 1 : 0;
            if (step > 25 * 10 && !rider.info.finished && step % 5 == 0) {
                const std::optional<GroundSample> ground = groundNear(map, rider.machine.body.pos.x, rider.machine.body.pos.y, rider.machine.body.pos.z);
                on_road += ground && ground->surface == Surface::ROAD ? 1 : 0;
                all++;
            }
        }
    }
    std::printf("      %zu of %zu riders finished in step %u; %.0f%% of the time on the road\n", finished, world.riders.size(), world.step, 100.0 * static_cast<double>(on_road) / static_cast<double>(std::max<std::size_t>(all, 1)));
    return {finished == world.riders.size(), static_cast<double>(on_road) / static_cast<double>(std::max<std::size_t>(all, 1))};
}

// Computer riders have to get to the finish, on the road.
void testRace(const char* what, const WorldRoad& road, bool has_laps) {
    WorldMap map = makeMap();
    ContentList<Track> tracks;
    WorldFile file;
    file.roads.push_back(road);
    AddedWorlds added = addWorlds(map, tracks, std::vector<ModWorld>{{"my_world", file, 1}});
    const TextId id = trackIdOf("my_world", 0);
    const Track* const track = tracks.find(id);
    expect(track != nullptr, what);
    if (track == nullptr) {
        return;
    }
    World world;
    world.content = madeUpContent();
    addTrack(world, map, id, *track);
    const TrackPath* const path = world.content.tracks.find(id)->path.get();
    expect(path != nullptr && (path->start != 0) == road.is_loop, "it has a path, and a ring is a circuit");
    if (path == nullptr) {
        return;
    }
    std::printf("      %.0f m, a lap %.0f m, %d nodes, %zu turns\n", path->path_length, path->lap_length, path->nodeCount(), path->turns.size());
    world.rules.mode = has_laps ? GameMode::THREE_LAPS : world.rules.mode;
    const RideResult result = ride(world, map, id);
    expect(result.all_finished, "all computer riders get to the finish");
    // Round a small ring they are too fast.
    expect(result.on_road > (has_laps ? 0.5 : 0.8), "and mostly ride on the road");
}

// The same on the world's own road, to compare.
void rideOld() {
    World world;
    world.content = madeUpContent();
    ride(world, madeUpMap(), SHORT_TRACK);
}

void testRoads() {
    WorldMap map = makeMap();
    ContentList<Track> tracks;
    WorldFile file;
    file.roads.push_back(makeRoad({{180, -900}, {200, -600}, {150, -300}, {0, -100}, {-60, 200}, {-40, 600}}));  // over the old road, and over hills
    AddedWorlds added = addWorlds(map, tracks, std::vector<ModWorld>{{"my_world", file, 1}});
    expect(added.roads.size() == 1 && tracks.size() == 1 && !added.cells_before.empty(), "a road is added, with a track");
    const RoadMesh& mesh = added.roads.front();
    expect(mesh.road_indices > 0 && mesh.indices.size() > mesh.road_indices && mesh.colors.size() == mesh.vertices.size() * 4 && mesh.picture.pixels.size() == static_cast<std::size_t>(mesh.picture.width) * mesh.picture.height * 4,
           "and something to draw");
    expect(std::ranges::all_of(mesh.vertices, [](const Vertex& vertex) { return std::isfinite(vertex.position.z) && vertex.normal.z > 0; }), "seen from above");
    const RideTuning tuning = made_up::makeRideTuning();
    const RoadShape shape = shapeRoad(makeMap(), file.roads.front());
    const RoadResult rolled = rollOver({map, tuning.surfaces}, shape, 0.4f);
    expect(rolled.gaps == 0, "no gaps in the ground");
    expect(rolled.bumps == 0, "one rolls onto it and off again without a great bump");
    expect(rolled.not_on_road * 100 < rolled.sections && rolled.along_road > 0.999f, "and is on the road there");

    // Made twice it is the same: every PC has to get the same one.
    WorldMap again = makeMap();
    ContentList<Track> other_tracks;
    addWorlds(again, other_tracks, std::vector<ModWorld>{{"my_world", file, 1}});
    expect(std::ranges::equal(map.cells, again.cells, isSameCell), "the same on every PC");
    removeWorlds(map, tracks, added);
    const WorldMap before = makeMap();
    expect(std::ranges::equal(map.cells, before.cells, isSameCell) && tracks.size() == 0, "and all is as before without it");

    WorldRoad bridge = makeRoad({{180, -900}, {180, -700}, {180, -500}, {180, -300}});
    bridge.points[1].lift = bridge.points[2].lift = 12;
    const RoadShape high = shapeRoad(before, bridge);
    const auto highest = std::ranges::max_element(high.sections, {}, [](const RoadSection& section) { return section.left.height; });
    expect(highest != high.sections.end() && highest->left.height > 12 && highest->left.height < 16, "a lifted road is a bridge");
    expect(shapeRoad(before, makeRoad({{1, 1}})).sections.empty() && shapeRoad(before, makeRoad({{1, 1}, {1, 1}})).sections.empty(), "one point is no road");
}

bool isAt(const Vec3f& place, const Vec3f& wanted) { return RR_vec3Distance(place, wanted) < 0.001f; }

void testEdit() {
    const GroundHeight flat = [](float x, float, float) { return x < 1000 ? std::optional(x > 50 ? 10.0f : 0.0f) : std::nullopt; };
    WorldFile world;
    world.props.push_back({CRATE, {0, 0, 0}, {}, {1, 1, 1}});
    world.props.push_back({CRATE, {20, 0, 2}, {}, {1, 1, 1}});
    world.roads.push_back(makeRoad({{0, 100}, {30, 100}}));
    world.roads[0].points[0].position.z = world.roads[0].points[1].position.z = 0;
    EditSelection both = {.props = {0, 1}, .road = {}, .points = {}};
    expect(middleOf(world, both) && isAt(*middleOf(world, both), {10, 0, 1}) && !middleOf(world, {}), "the middle of what is selected");
    moveSelected(world, both, {40, 0, 0}, flat);
    expect(isAt(world.props[0].position, {40, 0, 0}) && isAt(world.props[1].position, {60, 0, 12}), "what is moved stays as high above the ground");
    moveSelected(world, both, {-40, 0, 1}, flat);
    expect(isAt(world.props[0].position, {0, 0, 1}) && isAt(world.props[1].position, {20, 0, 3}), "or is lifted");
    moveSelected(world, both, {0, 0, -1}, flat);
    turnSelected(world, both, {10, 0, 0}, {0, 0, 1}, 90, flat);
    expect(isAt(world.props[0].position, {10, -10, 0}) && std::fabs(world.props[0].turn.z - 90) < 0.01f, "they turn around their middle");
    turnSelected(world, both, {10, 0, 0}, {0, 0, 1}, -90, flat);
    scaleSelected(world, both, {10, 0, 0}, {2, 2, 2}, flat);
    expect(world.props[0].scale.x == 2 && isAt(world.props[0].position, {-10, 0, 0}) && isAt(world.props[1].position, {30, 0, 2}), "and grow away from it");
    scaleSelected(world, {.props = {0}, .road = {}, .points = {}}, {0, 0, 0}, {100, 1, 0.001f}, flat);
    expect(world.props[0].scale.x == WorldFile::LARGEST && world.props[0].scale.y == 2 && world.props[0].scale.z == WorldFile::SMALLEST, "but not without end");
    WorldFile far_away = world;
    moveSelected(far_away, both, {1e6f, 0, 1e6f}, flat);
    std::string error;
    expect(readWorld(writeWorld(far_away), error).has_value(), "nor so far away that the file can't have it");
    EditSelection point = {.props = {}, .road = 0, .points = {1}};
    moveSelected(world, point, {30, 0, 5}, flat);
    expect(world.roads[0].points[1].position.x == 60 && world.roads[0].points[1].position.z == 10 && world.roads[0].points[1].lift == 5, "a road's point stays on the ground, and the road above it");
    EditSelection copied = {.props = {1}, .road = {}, .points = {}};
    expect(copySelected(world, copied) && world.props.size() == 3 && copied.props == std::set<std::size_t>{2}, "a copy is selected");
    deleteSelected(world, copied);
    expect(world.props.size() == 2 && copied.isEmpty(), "and gone");
    copied.road = 0;
    deleteSelected(world, copied);
    expect(world.roads.empty(), "a road too");
    WorldFile full;
    full.props.assign(WorldFile::MOST_PROPS, {CRATE, {}, {}, {1, 1, 1}});
    EditSelection one = {.props = {0}, .road = {}, .points = {}};
    expect(!copySelected(full, one) && full.props.size() == WorldFile::MOST_PROPS, "but there is an end to copies");

    const std::filesystem::path folder = "worlds_test_mods";
    std::filesystem::remove_all(folder);
    {
        WorldDocument document(folder);
        expect(document.mod() == WorldDocument::FIRST_MOD && document.world().isEmpty() && document.isSaved(), "a new world");
        document.change(world);
        expect(!document.isSaved() && document.undo() && document.world().isEmpty() && document.isSaved() && document.redo() && !document.redo(), "undo and redo");
        expect(document.save() && document.isSaved(), "saved");
    }
    {
        WorldDocument document(folder);
        expect(writeWorld(document.world()) == writeWorld(world), "and opened again");
        std::vector<std::string> problems;
        const std::vector<Mod> mods = readMods(folder, problems);
        expect(problems.empty() && mods.size() == 1 && worldsOf(mods).size() == 1, "it is a mod that the game reads");
        document.openNext(1);
        expect(document.mod() != WorldDocument::FIRST_MOD && document.world().isEmpty(), "and there can be another one");
    }
    const std::filesystem::path file = folder / WorldDocument::FIRST_MOD / WORLD_FILE;
    std::ofstream(file) << "{ broken";
    {
        WorldDocument document(folder);
        expect(!document.problem().empty() && !document.save(), "a broken file isn't written over");
        expect(std::filesystem::file_size(file) == 8, "it stays as it is");
    }
    std::filesystem::remove_all(folder);
}

}  // namespace

int main() {
    testFile();
    testEdit();
    testProps();
    testRoads();
    rideOld();
    testRace("a race over a straight new road", makeRoad({{190, -1500}, {190, -1200}, {190, -900}, {190, -500}}), false);
    testRace("a race over a winding one", makeRoad({{180, -900}, {200, -600}, {150, -300}, {0, -100}, {-60, 200}, {-40, 600}}), false);
    testRace("three laps on a ring", makeRoad({{0, 0}, {180, 80}, {190, 400}, {40, 500}, {-90, 300}}, true), true);
    return finishTest("worlds_test");
}
