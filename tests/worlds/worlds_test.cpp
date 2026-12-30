// world.json, and what it adds to a made-up world: props that one crashes into, and roads that one can ride on and race over.
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <set>

#include "../attachments_mod.hpp"
#include "../check_test.hpp"
#include "../game/made_up_world.hpp"
#include "../moving_glb.hpp"
#include "game/physics/static_things.hpp"
#include "game/race/race_step.hpp"
#include "game/riders/pick.hpp"
#include "game/things/object_shape.hpp"
#include "road_checks.hpp"
#include "worlds/added_world.hpp"
#include "worlds/own_models.hpp"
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
    std::vector<std::string> problems;
    const std::optional<WorldFile> read = readWorld(text, problems);
    expect(read && writeWorld(*read) == text, "a world.json is read as it was written");
    expect(read && read->props.size() == 2 && read->props[0].scale.y == 2 && read->props[0].turn.z == 90 && read->props[1].model == TREE, "its props");
    expect(read && read->roads.size() == 1 && read->roads[0].points[1].lift == 4.5f && read->roads[0].is_loop && read->roads[0].color.blue == 255 && read->roads[0].middle == MiddleLine::DOUBLE,
           "its roads");
    const std::optional<WorldFile> empty = readWorld("{}", problems);
    expect(empty && empty->isEmpty() && problems.empty(), "an empty one");
    for (const char* const wrong : {"[]", "{\"prop\": []}", "{\"props\": [{\"model\": \"base:model_crate\"}]}", "{\"props\": [{\"model\": \"../x\", \"place\": [0, 0, 0]}]}",
                                    "{\"props\": [{\"model\": \"base:model_crate\", \"place\": [0, 0]}]}", "{\"props\": [{\"model\": \"base:model_crate\", \"place\": [0, 0, 1e30]}]}",
                                    "{\"props\": [{\"model\": \"base:model_crate\", \"place\": [0, 0, 0], \"scale\": [0, 1, 1]}]}", "{\"roads\": [{\"points\": []}]}",
                                    "{\"roads\": [{\"name\": \"A\", \"points\": [[1, 2]]}]}", "{\"roads\": [{\"name\": \"A\", \"points\": [], \"width\": 500}]}",
                                    "{\"roads\": [{\"name\": \"A\", \"points\": [], \"color\": \"red\"}]}", "{\"roads\": [{\"name\": \"A\", \"points\": [], \"middle\": \"no\"}]}",
                                    "{\"roads\": [{\"name\": \"A\", \"points\": [], \"look\": \"lava\"}]}", "{\"roads\": [{\"name\": \"A\", \"points\": [], \"start_hook\": {\"straight\": 900}}]}", "{\"objects\": [{\"model\": \"base:model_crate\"}]}",
                                    "{\"objects\": [{\"model\": \"a:model_b\", \"shape\": \"ball\"}]}", "{\"objects\": [{\"model\": \"a:model_b\", \"size\": [1, 2, 0]}]}"}) {
        problems.clear();
        const std::optional<WorldFile> left = readWorld(wrong, problems);
        std::printf("      %s\n", problems.empty() ? "" : problems.front().c_str());
        expect(problems.size() == 1 && (!left || left->isEmpty()), "a wrong entry is left out");
    }
    problems.clear();
    const std::optional<WorldFile> half = readWorld("{\"props\": [{\"model\": 5}, {\"model\": \"base:model_crate\", \"place\": [1, 2, 3]}], \"more\": 1}", problems);
    expect(half && half->props.size() == 1 && problems.size() == 2, "and the others stay");
    expect(half && writeWorld(*half).find("\"model\": 5") != std::string::npos && writeWorld(*half).find("\"more\": 1") != std::string::npos, "saving doesn't lose what wasn't understood");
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
    AddedWorlds added = addWorlds(map, tracks, std::vector<ModWorld>{{"my_world", file, 77, {}}});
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
    AddedWorlds added = addWorlds(map, tracks, std::vector<ModWorld>{{"my_world", file, 1, {}}});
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
    AddedWorlds added = addWorlds(map, tracks, std::vector<ModWorld>{{"my_world", file, 1, {}}});
    expect(added.roads.size() == 1 && tracks.size() == 1 && !added.cells_before.empty(), "a road is added, with a track");
    const RoadMesh& mesh = added.roads.front();
    expect(mesh.parts.size() >= 2 && std::ranges::count_if(mesh.parts, &RoadMesh::Part::is_road) == 1 && mesh.colors.size() == mesh.vertices.size() * 4,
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
    addWorlds(again, other_tracks, std::vector<ModWorld>{{"my_world", file, 1, {}}});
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
    EditSelection both = {.props = {0, 1}, .road = {}, .points = {}, .zones = {}, .race = {}, .race_points = {}};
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
    scaleSelected(world, {.props = {0}, .road = {}, .points = {}, .zones = {}, .race = {}, .race_points = {}}, {0, 0, 0}, {100, 1, 0.001f}, flat);
    expect(world.props[0].scale.x == WorldFile::LARGEST && world.props[0].scale.y == 2 && world.props[0].scale.z == WorldFile::SMALLEST, "but not without end");
    WorldFile far_away = world;
    moveSelected(far_away, both, {1e6f, 0, 1e6f}, flat);
    std::vector<std::string> problems;
    expect(readWorld(writeWorld(far_away), problems) && problems.empty(), "nor so far away that the file can't have it");
    EditSelection point = {.props = {}, .road = 0, .points = {1}, .zones = {}, .race = {}, .race_points = {}};
    moveSelected(world, point, {30, 0, 5}, flat);
    expect(world.roads[0].points[1].position.x == 60 && world.roads[0].points[1].position.z == 10 && world.roads[0].points[1].lift == 5, "a road's point stays on the ground, and the road above it");
    WorldFile hooked = world;
    hooked.roads.push_back(hooked.roads[0]);
    hooked.roads[1].name = "Hooked";
    hooked.roads[1].start_hook = RoadHook{hooked.roads[0].name};
    const Vec3f at_hook = hooked.roads[1].points.front().position, at_end = hooked.roads[1].points.back().position;
    moveSelected(hooked, {.props = {}, .road = 0, .points = {}, .zones = {}, .race = {}, .race_points = {}}, {300, 0, 0}, flat);
    expect(hooked.roads[1].points.front().position.x == at_hook.x + 300 && hooked.roads[1].points.back().position.x == at_end.x && hooked.roads[1].start_hook, "a road's end goes with the road that it is hooked onto");
    EditSelection copied = {.props = {1}, .road = {}, .points = {}, .zones = {}, .race = {}, .race_points = {}};
    expect(copySelected(world, copied) && world.props.size() == 3 && copied.props == std::set<std::size_t>{2}, "a copy is selected");
    deleteSelected(world, copied);
    expect(world.props.size() == 2 && copied.isEmpty(), "and gone");
    copied.road = 0;
    deleteSelected(world, copied);
    expect(world.roads.empty(), "a road too");
    WorldFile full;
    full.props.assign(WorldFile::MOST_PROPS, {CRATE, {}, {}, {1, 1, 1}});
    EditSelection one = {.props = {0}, .road = {}, .points = {}, .zones = {}, .race = {}, .race_points = {}};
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
        const std::vector<Mod> mods = readMods(folder, problems);
        expect(problems.empty() && mods.size() == 1 && worldsOf(mods).size() == 1, "it is a mod that the game reads");
        Mod packed = mods[0];
        packed.info.id = "packed_world";
        writePackedMod(folder / "packed_world.or64mod", packed);
        WorldDocument both(folder);
        both.openNext(1);
        expect(both.mod() == "packed_world" && both.isLocked() && writeWorld(both.world()) == writeWorld(world), "a packed one is shown");
        both.change({});
        expect(!both.world().isEmpty() && !both.save(), "but not changed");
        std::filesystem::remove(folder / "packed_world.or64mod");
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

Mod modWith(const std::string& id, std::map<std::string, std::string> files) {
    Mod mod;
    mod.info.id = id;
    mod.info.version = 1;
    mod.files = std::move(files);
    return mod;
}

// Each mod has a world of its own, and all together are the world.
void testMods() {
    const std::string statue = attachments_mod::boxAsGlb(2, 3, 1, 0);  // 2 m from side to side, 3 m high, 1 m from front to back
    const Mod park = modWith("park", {{WORLD_FILE, R"({"objects": [{"model": "park:model_pole", "shape": "post", "size": [0.4, 0.4, 5]}, {"model": "park:model_ghost", "shape": "none"}],
        "props": [{"model": "park:model_statue", "place": [60, 100, 0]}, {"model": "park:model_pole", "place": [70, 100, 0]}, {"model": "park:model_ghost", "place": [80, 100, 0]},
                  {"model": "park:model_gone", "place": [90, 100, 0]}, {"model": "base:model_crate"}]})"},
                                      {"models/model_statue.glb", statue}, {"models/model_pole.glb", statue}, {"models/model_ghost.glb", statue}, {"models/model_unused.glb", statue}});
    const Mod town = modWith("town", {{WORLD_FILE, R"({"props": [{"model": "base:model_crate", "place": [60, 120, 0]}, {"model": "park:model_statue", "place": [60, 140, 0]}]})"}});
    const Mod broken = modWith("broken", {{WORLD_FILE, "{ this is no JSON"}});
    const Mod other = modWith("other", {{"main.lua", ""}});
    const std::vector<Mod> mods = {broken, other, park, town};
    const std::vector<ModWorld> worlds = worldsOf(mods);
    expect(worlds.size() == 2 && worlds[0].mod == "park" && worlds[1].mod == "town", "the worlds of two mods, and a broken one doesn't stop them");
    expect(worlds[0].models.size() == 3 && worlds[1].models.empty(), "each model once, and none that isn't used");
    expect(worldsWithAllModels(mods)[0].models.size() == 4, "the editor has all of them");

    WorldMap map = makeMap();
    ContentList<Track> tracks;
    AddedWorlds added = addWorlds(map, tracks, worlds);
    expect(added.props.size() == 5 && map.object_kinds.size() == makeMap().object_kinds.size() + 3, "the props of both, without the one whose model is gone");
    const std::optional<int> kind = solidKindOf(map, *TextId::parse("park:model_statue")), pole = solidKindOf(map, *TextId::parse("park:model_pole"));
    expect(kind && map.object_kinds[*kind].is_box && map.object_kinds[*kind].width_cm == 100 && map.object_kinds[*kind].depth_cm == 200 && map.object_kinds[*kind].height_cm == 300, "a box around the model");
    expect(pole && !map.object_kinds[*pole].is_box && map.object_kinds[*pole].width_cm == 40 && map.object_kinds[*pole].height_cm == 500, "or what the mod says");
    const WorldCell& cell = map.cells[squareAt(map, 60, 100)->cell];
    expect(countOf(cell, *TextId::parse("park:model_statue")) == 1 && countOf(cell, *TextId::parse("park:model_ghost")) == 0 &&
               std::ranges::count(cell.scenery, *TextId::parse("park:model_ghost"), &SceneryItem::model) == 1,
           "one goes through a ghost, and sees it");
    const std::uint32_t both = added.checksum;
    removeWorlds(map, tracks, added);
    const WorldMap before = makeMap();
    expect(std::ranges::equal(map.cells, before.cells, isSameCell) && map.object_kinds.size() == before.object_kinds.size() && map.added == 0, "and all is as before without them");

    Mod changed = park;
    changed.files["models/model_statue.glb"] = attachments_mod::boxAsGlb(2, 4, 1, 0);
    expect(checksumOf(worldsOf(std::vector<Mod>{changed, town})) != both, "another model is another world");
    expect(checksumOf(worldsOf(std::vector<Mod>{town, park})) != both && checksumOf(worldsOf(std::vector<Mod>{park})) != both, "so is another order, or one less");
    const std::vector<Mod> only = onlyWorlds(mods);
    expect(only.size() == 2 && only[0].files.size() == 4 && !only[0].files.contains("models/model_unused.glb") && checksumOf(worldsOf(only)) == both, "a replay keeps what the world needs");
    AddedWorlds none = addWorlds(map, tracks, worldsOf(std::vector<Mod>{other}));
    expect(none.checksum == 0 && std::ranges::equal(map.cells, before.cells, isSameCell), "without such a mod nothing is changed");
}

// What one crashes into, as the model's own file says.
void testHitBoxes() {
    const std::string arch = movingGlb({{"arch", -1, {0, 0, 0}, 9}, {"_collision", -1, {4, 0, 0}, 2}, {"_collision.001", -1, {4, 0, 1}, 2}}, "");  // a box 1 m deep, 2 m wide and high, from 4 m to its left
    std::string problem;
    const TextId id = *TextId::parse("park:model_arch");
    const std::optional<ObjectKind> kind = kindOf(id, arch, nullptr, problem);
    expect(kind && kind->is_box && kind->width_cm == 100 && kind->depth_cm == 200 && kind->height_cm == 200 && RR_vec3Distance(kind->box_foot, {0.5f, 5, 0}) < 1e-4f, "the file has a box for that");
    if (!kind) {
        return;
    }
    const Wall box = boxOf(*kind, {10, 20, 3}, RR_quatFromDir2(0, 1), {1, 1, 2});  // it looks along y, so its left is -x
    expect(RR_vec3Distance(box.a, {6, 20, 3}) < 1e-3f && RR_vec3Distance(box.b, {6, 21, 3}) < 1e-3f && box.height == 4 && box.thickness == 2, "it turns and grows with the thing");
    ObjectKind usual = *kind;
    usual.box_foot = {};
    expect(boxOf(usual, {10, 20, 3}, RR_quatFromDir2(0, 1)).a.x == 11, "without one it is around the thing's place");
    WorldModel object;
    object.model = id;
    object.size = Vec3f{3, 3, 3};
    const std::optional<ObjectKind> told = kindOf(id, arch, &object, problem);
    expect(told && told->width_cm == 300 && RR_vec3Length(told->box_foot) == 0, "a size in the world.json counts more");
    object.size.reset();
    const std::optional<ObjectKind> lit = kindOf(id, arch, &object, problem);
    expect(lit && lit->depth_cm == 200 && lit->box_foot.y == 5, "an entry without a size leaves it as it is");

    MovingObject thing;
    thing.turn = RR_quatFromDir2(0, 1);
    thing.scale = 2;
    expect(RR_vec3Distance(boxOf(*kind, thing, {0, 0, 0}).a, {-8, 0, 0}) < 1e-3f && reachOf(*kind, thing) > 10, "the same for one that a script has put there");
    thing.is_loose = true;
    expect(std::fabs(boxOf(*kind, thing, {0, 0, 0}).a.x - 2) < 1e-3f, "but a loose one has it around itself");

    // One rides against the box that is far from the thing's own place: it has to be in the lists there.
    WorldMap map = makeMap();
    ContentList<Track> tracks;
    const Mod park = modWith("park", {{WORLD_FILE, R"({"props": [{"model": "park:model_arch", "place": [60, 100, 0], "scale": [1, 9, 1]}]})"}, {"models/model_arch.glb", arch}});
    const AddedWorlds added = addWorlds(map, tracks, worldsOf(std::vector<Mod>{park}));
    const std::optional<SquarePlace> there = squareAt(map, 60, 145);
    const auto isListed = [&] {
        const WorldCell& cell = map.cells[there->cell];
        const ListPart& list = cell.squares[there->square].scenery;
        return std::ranges::any_of(std::span(cell.scenery_numbers).subspan(list.first, list.count), [&](std::uint32_t number) { return cell.scenery[number].model == id; });
    };
    expect(added.props.size() == 1 && there && isListed(), "where the box is, the thing is known");
}

void testZones() {
    const std::string text = R"({"zones": [{"name": "my_mod:cow_crossing", "place": [10, 0, 0], "radius": 0.5, "height": 4, "color": "#ff0000"},
        {"name": "my_mod:later", "shape": "box", "place": [0, 0, 0], "size": [1, 2, 3]}, {"name": "no name", "place": [0, 0, 0]}]})";
    std::vector<std::string> problems;
    const std::optional<WorldFile> world = readWorld(text, problems);
    expect(world && world->zones.size() == 1 && problems.size() == 2 && world->zones[0].id.text() == "my_mod:cow_crossing", "a zone, and two that this version doesn't know");
    std::vector<std::string> again;
    const std::string saved = world ? writeWorld(*world) : "";
    const std::optional<WorldFile> same = readWorld(saved, again);
    expect(same && same->zones.size() == 1 && again.size() == 2 && writeWorld(*same) == saved && saved.find("color") != std::string::npos && saved.find("size") != std::string::npos,
           "nothing of them is lost when it is saved");
    if (!world) {
        return;
    }
    WorldMap map = makeMap();
    ContentList<Track> tracks;
    const std::vector<Mod> mods = {modWith("my_mod", {{WORLD_FILE, text}})};
    AddedWorlds added = addWorlds(map, tracks, worldsOf(mods));
    expect(map.zones.size() == 1 && map.added != 0, "it is in the map, and online everybody needs it");

    World race;
    const RiderId id = race.riders.add({});
    ZoneWatch watch;
    const auto go = [&](const Vec3f& place) {
        race.riders.find(id)->body.body.pos = place;
        return watch.step(race, map.zones);
    };
    expect(go({5, 0, 1}).empty() && go({5.2f, 0, 1}).empty(), "nothing happens beside it");
    const std::vector<ZoneEvent> through = go({14, 0, 1});
    expect(through.size() == 2 && through[0].enters && !through[1].enters && through[0].rider == id, "who is through it in one step enters and leaves it");
    expect(go({14, 0, 1}).empty() && go({6, 3, 1}).empty(), "and past it nothing");
    expect(go({6, 0, 9}).empty() && go({14, 0, 9}).empty(), "nor above it");
    const std::vector<ZoneEvent> in = go({10, 0, 2});
    expect(in.size() == 1 && in[0].enters && go({10.1f, 0, 2}).empty(), "whoever stays in it enters it once");
    expect(go({10.6f, 0, 2}).size() == 1 && go({10.7f, 0, 2}).empty(), "and leaves it once");
    go({2, 0, 1});
    expect(go({40, 0, 1}).empty(), "whoever is put somewhere else doesn't ride through");
    watch.startRace();
    expect(go({10, 0, 1}).size() == 1, "whoever starts in it enters it");
    race.riders.remove(id);
    expect(watch.step(race, map.zones).empty(), "and is forgotten when he is gone");
    removeWorlds(map, tracks, added);
    expect(map.zones.empty(), "without the mod it is gone");

    const GroundHeight flat = [](float, float, float) { return std::optional(0.0f); };
    WorldFile edited = *world;
    EditSelection one;
    one.zones = {0};
    moveSelected(edited, one, {5, 0, 1}, flat);
    scaleSelected(edited, one, {}, {4, 4, 1}, flat);
    expect(isAt(edited.zones[0].position, {15, 0, 1}) && edited.zones[0].radius == 2 && edited.zones[0].height == 4, "it is moved, and made wider alone");
    scaleSelected(edited, one, {}, {1, 1, 2}, flat);
    expect(edited.zones[0].radius == 2 && edited.zones[0].height == 8, "or higher alone");
    expect(copySelected(edited, one) && edited.zones.size() == 2 && one.zones.contains(1), "copied");
    deleteSelected(edited, one);
    expect(edited.zones.size() == 1 && one.isEmpty(), "and deleted");
}

}  // namespace

int main() {
    testFile();
    testZones();
    testMods();
    testHitBoxes();
    testEdit();
    testProps();
    testRoads();
    rideOld();
    testRace("a race over a straight new road", makeRoad({{190, -1500}, {190, -1200}, {190, -900}, {190, -500}}), false);
    testRace("a race over a winding one", makeRoad({{180, -900}, {200, -600}, {150, -300}, {0, -100}, {-60, 200}, {-40, 600}}), false);
    testRace("three laps on a ring", makeRoad({{0, 0}, {180, 80}, {190, 400}, {40, 500}, {-90, 300}}, true), true);
    return finishTest("worlds_test");
}
