// Races that somebody makes by clicking points along the roads of the real world, and the lamps along drawn roads.
#include <chrono>
#include <cmath>

#include "../assets/read_file.hpp"
#include "../check_test.hpp"
#include "assets/assets.hpp"
#include "game/race/race_content.hpp"
#include "game/race/track_path.hpp"
#include "worlds/added_world.hpp"
#include "worlds/road_ground.hpp"
#include "worlds/road_mouth.hpp"

namespace {

using Clock = std::chrono::steady_clock;
double msSince(Clock::time_point start) { return std::chrono::duration<double, std::milli>(Clock::now() - start).count(); }

Vec3f pointOn(const TrackPath& path, float dist, float aside = 0) {
    int node = 0;
    float t = 0;
    RR_pathPlaceAt(path, dist, 0, node, t);
    const Vec2f middle = RR_bezier2Point(path.nodeCurve(node), t), left = RR_bezier2Normal(path.nodeCurve(node), t);
    return {middle.x + left.x * aside, middle.y + left.y * aside, 0};
}

// Points beside the middle of an original track, as somebody clicks them.
WorldRace raceAlong(const TrackPath& path, int points) {
    WorldRace race;
    race.name = "Along";
    for (int i = 0; i < points; i++) {
        race.points.push_back(pointOn(path, path.path_length * static_cast<float>(i) / static_cast<float>(points - 1), i % 2 == 0 ? 3.0f : -3.0f));
    }
    return race;
}

void testOriginals(const Assets& assets, const Content& content, const Ground& ground) {
    int tried = 0, found = 0, same = 0;
    double worst_ms = 0;
    for (const auto& [id, kind] : content.tracks) {
        if (kind.path->start != 0) {
            continue;
        }
        tried++;
        const WorldRace race = raceAlong(*kind.path, 12);
        const Clock::time_point start = Clock::now();
        const RaceRoute route = findRoute(assets.world.roads, {}, race);
        worst_ms = std::max(worst_ms, msSince(start));
        if (!route.track) {
            std::printf("      %s: problem %d at point %zu, %.0f of %.0f m\n", id.text().c_str(), static_cast<int>(route.problem), route.point, route.length, kind.path->path_length);
            continue;
        }
        const std::shared_ptr<const TrackPath> path = buildTrackPath(*route.track, ground);
        found += path != nullptr && path->start == 0 ? 1 : 0;
        // A click exactly between two curves may take the one before, with a junction more.
        const bool is_same = path != nullptr && std::fabs(route.length - kind.path->path_length) < 60 && path->turns.size() >= kind.path->turns.size() && path->turns.size() <= kind.path->turns.size() + 1;
        same += is_same ? 1 : 0;
        if (!is_same) {
            std::printf("      %s: %.0f m and %zu turns, not %.0f and %zu\n", id.text().c_str(), route.length, path ? path->turns.size() : 0, kind.path->path_length, kind.path->turns.size());
        }
    }
    std::printf("      %d of %d ways found, %d as the original's, %.1f ms at most\n", found, tried, same, worst_ms);
    expect(tried > 40 && found == tried && same == tried, "twelve clicks along an original track make the same race");
}

void testProblems(const Assets& assets, const Content& content) {
    const TrackPath& path = *content.tracks.find(*TextId::parse("base:track_milk_run"))->path;
    WorldRace race;
    race.name = "Short";
    expect(findRoute(assets.world.roads, {}, race).problem == RouteProblem::TOO_FEW_POINTS, "without points there is no race");
    race.points = {pointOn(path, 100), pointOn(path, 250)};
    expect(findRoute(assets.world.roads, {}, race).problem == RouteProblem::TOO_SHORT, "150 metres are too few");
    race.points = {pointOn(path, 100), {0, 90000, 0}};
    const RaceRoute lost = findRoute(assets.world.roads, {}, race);
    expect(lost.problem == RouteProblem::NO_WAY && lost.point == 1, "a point beside all roads is named");
}

// Round the block: every point of a track that is on the way of a circuit.
void testCircuits(const Assets& assets, const Content& content, const Ground& ground) {
    int found = 0, wrong = 0;
    for (const auto& [id, kind] : content.tracks) {
        if (kind.path->start != 0) {
            continue;
        }
        WorldRace race;
        race.name = "Round";
        race.is_circuit = true;
        race.points = {pointOn(*kind.path, kind.path->path_length * 0.3f), pointOn(*kind.path, kind.path->path_length * 0.6f)};
        const RaceRoute route = findRoute(assets.world.roads, {}, race);
        const std::shared_ptr<const TrackPath> path = route.track ? buildTrackPath(*route.track, ground) : nullptr;
        if (path) {
            const bool is_right = path->start != 0 && std::fabs(path->lap_length - route.length) < 30;
            if (!is_right) {
                std::printf("      %s: a lap is %.0f m, not %.0f\n", id.text().c_str(), path->lap_length, route.length);
            }
            wrong += is_right ? 0 : 1;
            found++;
        }
    }
    std::printf("      %d circuits\n", found);
    expect(found > 40 && wrong == 0, "one can also race round and round");
}

// From an old road onto a new one, and on a new one from an old road to the next.
void testDrawnRoads(Assets& assets, const Ground& ground) {
    const WorldMap original = assets.world;
    const Vec3f at = {6404.28f, 5368.57f, 431.59f};  // beside a country road
    const std::optional<RoadEdge> edge = edgeOfGame(original, at, 20);
    const std::optional<MouthPlan> plan = edge ? possibleMouth(original, *edge, edge->width / 2) : std::nullopt;
    expect(plan.has_value(), "there is an edge for a hook");
    if (!plan) {
        return;
    }
    WorldFile file;
    WorldRoad road;
    road.name = "New";
    road.width = 9;
    road.start_hook = RoadHook();
    for (const float dist : {0.0f, 150.0f, 300.0f, 450.0f}) {
        const Vec2f place = {plan->place().x + plan->out().x * dist, plan->place().y + plan->out().y * dist};
        const std::optional<GroundSample> here = groundNear(original, place.x, place.y, at.z);
        road.points.push_back({{place.x, place.y, here ? here->height : at.z}, 0});
    }
    road.lamps = RoadLamps{40, LampSides::BOTH, RoadLamps::usualModel()};
    file.roads = {road};
    WorldRace race;
    race.name = "Out of town";
    race.level = WorldRace::CUSTOM_LEVEL;
    race.bike_level = 3;
    race.riders = 6;
    race.aggression = 2.5f;
    race.weather = Weather{.rain = 0.5f, .clouds = 1};
    race.sun_height = -24;
    const std::optional<GroundSample> old_road = groundNear(original, at.x, at.y, at.z);
    expect(old_road.has_value(), "the old road is there");
    // 200 metres along the old road, from its nearest curve.
    const Vec2f aside = {-plan->out().y, plan->out().x};
    race.points = {{at.x + aside.x * 200, at.y + aside.y * 200, at.z}, road.points[1].position, road.points[3].position};
    file.races = {race};
    race.name = "And back";
    std::ranges::reverse(race.points);
    file.races.push_back(race);

    std::vector<std::string> problems;
    const std::optional<WorldFile> read = readWorld(writeWorld(file), problems);
    expect(read && problems.empty() && writeWorld(*read) == writeWorld(file) && read->races.size() == 2 && read->races[0].level == WorldRace::CUSTOM_LEVEL && read->races[0].ridersLevel() == 3 &&
               read->races[0].weather == file.races[0].weather && read->roads[0].lamps == road.lamps,
           "races and lamps are in the file");

    const std::size_t tracks_before = assets.tracks.size();
    AddedWorlds added = addWorlds(assets.world, assets.tracks, std::vector<ModWorld>{{"my_world", file, 1, {}}});
    const std::size_t lamps = std::ranges::count(added.props, RoadLamps::usualModel(), &PlacedProp::model);
    std::printf("      %zu lamps along %.0f m\n", lamps, added.laid[0].shape->length);
    expect(lamps > 14 && lamps <= 24, "a lamp every 40 metres on both sides");
    for (std::size_t i = 0; i < 2; i++) {
        const Track* const track = assets.tracks.find(raceIdOf("my_world", i));
        const std::shared_ptr<const TrackPath> path = track != nullptr ? buildTrackPath(*track, ground) : nullptr;
        expect(path != nullptr && track->own_roads != nullptr, "a race goes over the old road and the new one");
        if (path) {
            std::printf("      %s: %.0f m, %zu turns, %zu rows, %zu signs\n", track->title.c_str(), path->path_length, path->turns.size(), path->start_rows.size(), path->signs.size());
            expect(path->path_length > 450 && path->path_length < 800 && path->turns.size() == 1, "with the turn onto the other road");
            expect(!path->start_rows.empty(), "and room for many riders");
        }
    }
    // The game's own tracks and roads don't change.
    const Content content = raceContent(assets);
    expect(content.tracks.find(raceIdOf("my_world", 0)) != nullptr && content.tracks.find(raceIdOf("my_world", 0))->name_key == "Out of town", "the race's name is the track's");
    removeWorlds(assets.world, assets.tracks, added);
    expect(assets.tracks.size() == tracks_before, "without the mod they are gone");

    // Nothing drawn, or something drawn elsewhere: the network has the same roads.
    added = addWorlds(assets.world, assets.tracks, std::vector<ModWorld>{{"my_world", file, 1, {}}});
    const JoinedRoads joined = added.joined;
    const Clock::time_point start = Clock::now();
    const JoinedRoads again = joinRoads(original.roads, added.laid);
    std::printf("      %zu nodes in %zu roads, joined in %.1f ms, the game's %zu in %zu\n", again.network->nodes.size(), again.network->ends.size() / 2, msSince(start), original.roads.nodes.size(), original.roads.ends.size() / 2);
    const auto is_same = [](const RoadNode& a, const RoadNode& b) { return a.x == b.x && a.y == b.y && a.next_roads == b.next_roads && a.type == b.type; };
    expect(std::ranges::equal(joined.network->nodes, again.network->nodes, is_same), "always in the same way");
    removeWorlds(assets.world, assets.tracks, added);
    const JoinedRoads alone = joinRoads(original.roads, {});
    int differ = 0, first = -1;
    for (std::size_t road_end = 0; road_end < original.roads.ends.size(); road_end++) {
        const int old_node = original.roads.ends[road_end] + (road_end % 2 == 0 ? -1 : 1), new_node = alone.network->ends[road_end] + (road_end % 2 == 0 ? -1 : 1);
        if (original.roads.nodes[static_cast<std::size_t>(old_node)].next_roads != alone.network->nodes[static_cast<std::size_t>(new_node)].next_roads) {
            differ++;
            first = first < 0 ? static_cast<int>(road_end) : first;
        }
    }
    if (differ > 0) {
        std::printf("      %d junctions differ, the first at end %d\n", differ, first);
    }
    expect(alone.network->ends.size() == original.roads.ends.size() && differ == 0, "without drawn roads all junctions are the game's");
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
    const Content content = raceContent(*assets);
    const Ground ground = {assets->world, assets->ride_tuning.surfaces};
    testOriginals(*assets, content, ground);
    testProblems(*assets, content);
    testCircuits(*assets, content, ground);
    testDrawnRoads(*assets, ground);
    return finishTest("race_route_test");
}
