// Whom mods let the computer's riders go for, in whole races on the ROM's tracks: people at the road, a chosen rider, or nobody. Do
// they hit more of them than by themselves, does a race that was sent to another PC in the middle of it go on the same, and what does
// it cost? Needs the ROM, for its roads.
//
// The orders come from Lua, as a mod's do.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <format>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "../assets/read_file.hpp"
#include "../check_test.hpp"
#include "../road_input.hpp"
#include "assets/asset_names.hpp"
#include "assets/assets.hpp"
#include "debug/log.hpp"
#include "game/people/spawn.hpp"
#include "game/race/race.hpp"
#include "game/race/race_content.hpp"
#include "game/race/race_step.hpp"
#include "game/race/racer_info.hpp"
#include "game/race/road_place.hpp"
#include "game/race/rules.hpp"
#include "game/riders/pick.hpp"
#include "mods/race_scripts.hpp"
#include "net/script_steps.hpp"
#include "net/world_parts.hpp"

namespace {

void check(bool is_right, const std::string& what) { expect(is_right, what.c_str()); }

struct Setting {
    TrackNumber track = TRACK_BAYSIDE;
    std::uint32_t seed = 1;
    RaceLevel level = RaceLevel::LEVEL_1;
    int riders = 13;
    int people = 0;  // that stand along the track, one every so many metres; 0: none
    float vehicles_per_km = 0;
    int steps_per_second = 25;
};

struct Race {
    World world;
    std::unique_ptr<RaceScripts> scripts = makeLuaScripts();
    ScriptSteps script_steps;
    std::vector<RideEvent> events;

    Race(const Content& content, const Setting& setting, const std::string& script) {
        world.content = content;
        world.random.seed = setting.seed;
        world.rules.level = setting.level;
        world.rules.steps_per_second = setting.steps_per_second;
        world.rules.computer_riders.count = setting.riders;
        world.rules.vehicles_per_km = setting.vehicles_per_km;
        Mod mod;
        mod.info.id = "my_mod";
        mod.info.version = 1;
        mod.name = "my_mod";
        mod.files["main.lua"] = script;
        std::string error;
        if (!scripts->load({mod}, world, error)) {
            check(false, "the script loads: " + error);
        }
        expect(startRace(world, baseId(setting.track)), "a race");
        addComputerRiders(world);
        const TrackPath& path = *world.content.tracks.find(world.track)->path;
        for (float dist = 150; setting.people > 0 && dist < path.path_length - 50; dist += static_cast<float>(setting.people)) {
            // All over the road and its shoulders.
            int node = 0;
            float t = 0;
            RR_pathPlaceAt(path, dist, 0, node, t);
            const Bezier2 curve = path.nodeCurve(node);
            const PathNode& road = path.nodes[static_cast<std::size_t>(node)];
            const float left = roadWidth(road.left_width) + innerShoulder(road.left_shoulder) * 0.7f;
            const float right = roadWidth(road.right_width) + innerShoulder(road.right_shoulder) * 0.7f;
            const float offset = -left + (left + right) * std::fmod(dist * 0.618034f, 1.0f);
            const Vec2f middle = RR_bezier2Point(curve, t);
            const Vec2f to_left = RR_bezier2Normal(curve, t);
            const PersonId id = addPerson(world, {middle.x - to_left.x * offset, middle.y - to_left.y * offset, 0}, dist, FIRST_PERSON_SKIN);
            putOnGround(*world.people.find(id));
        }
        script_steps.raceBegins();
    }

    void step(const WorldMap& map) {
        events.clear();
        stepRace(world, map, {}, events);
        script_steps.run(*scripts, world, {}, events);
    }
};

struct Count {
    int run_over = 0, struck = 0, by_vehicle = 0, person_blows = 0;
    int blows = 0, blows_on_chosen = 0, swings = 0;
    int crashes = 0;
    int finished = 0;
    float seconds = 0;  // of the winner's
    double told = 0;    // that Lua heard of
};

double sharedNumber(const World& world, const char* name) {
    const auto found = world.shared_values.find(*TextId::parse(name));
    return found != world.shared_values.end() ? std::get<double>(found->second) : 0;
}

Count rideOne(const Content& content, const WorldMap& map, const Setting& setting, const std::string& script, float seconds = 200) {
    Race race(content, setting, script);
    const RiderId chosen = race.world.riders.idAt(3);
    Count count;
    const int steps = static_cast<int>(seconds * static_cast<float>(setting.steps_per_second));
    for (int i = 0; i < steps && race.world.race.phase != RacePhase::OVER; i++) {
        race.step(map);
        for (const RideEvent& event : race.events) {
            count.run_over += event.kind == RideEventKind::PERSON_RUN_OVER ? 1 : 0;
            count.struck += event.kind == RideEventKind::PERSON_KNOCKED_DOWN ? 1 : 0;
            count.by_vehicle += event.kind == RideEventKind::PERSON_HIT_BY_VEHICLE ? 1 : 0;
            count.person_blows += event.kind == RideEventKind::PERSON_STRUCK ? 1 : 0;
            const bool is_blow = event.kind == RideEventKind::BLOW || event.kind == RideEventKind::BIKE_KICKED || event.kind == RideEventKind::WHEEL_JAMMED;
            count.blows += is_blow ? 1 : 0;
            count.blows_on_chosen += is_blow && event.rider == chosen ? 1 : 0;
            count.swings += event.kind == RideEventKind::ATTACK_SWING ? 1 : 0;
            count.crashes += event.kind == RideEventKind::CRASH ? 1 : 0;
        }
    }
    for (const auto [id, rider] : race.world.riders) {
        count.finished += rider.info.finished ? 1 : 0;
    }
    count.told = sharedNumber(race.world, "my_mod:told");
    return count;
}

// Over several tracks.
Count ride(const char* what, const Content& content, const WorldMap& map, Setting setting, const std::string& script) {
    Count sum;
    for (const TrackNumber track : {TRACK_BAYSIDE, TRACK_CAKEWALK, TRACK_BRIDGE_TOLL, TRACK_RUSH_HOUR, TRACK_TWISTYLAND, TRACK_THE_EDGE}) {
        setting.track = track;
        const Count one = rideOne(content, map, setting, script);
        sum.run_over += one.run_over;
        sum.struck += one.struck;
        sum.by_vehicle += one.by_vehicle;
        sum.person_blows += one.person_blows;
        sum.blows += one.blows;
        sum.blows_on_chosen += one.blows_on_chosen;
        sum.swings += one.swings;
        sum.crashes += one.crashes;
        sum.finished += one.finished;
        sum.told += one.told;
        setting.seed++;
    }
    std::printf("      %-28s %4d run over, %3d struck down, %3d by vehicles, Lua heard of %.0f; %4d blows, %3d on the chosen one, %4d swings, %4d crashes, %d finished\n", what, sum.run_over, sum.struck,
                sum.by_vehicle, sum.told, sum.blows, sum.blows_on_chosen, sum.swings, sum.crashes, sum.finished);
    return sum;
}

const std::string COUNT_PEOPLE = "events.onPersonHit(function(event) shared.told = (shared.told or 0) + 1 assert(event.person.health() == 0) end)\n";
const std::string GO_FOR_PEOPLE = COUNT_PEOPLE + R"(
    events.onStep(function()
        for _, rider in ipairs(race.riders()) do
            rider.setTarget(rider.nearestPerson({ ahead = 250 }))
        end
    end))";
const std::string GO_FOR_NOBODY = COUNT_PEOPLE + "events.onRaceStart(function() for _, rider in ipairs(race.riders()) do rider.setTarget(false) end end)";
const std::string GO_FOR_ONE = COUNT_PEOPLE + R"(
    events.onRaceStart(function()
        local chosen = race.riders()[4]
        for _, rider in ipairs(race.riders()) do
            if rider ~= chosen then rider.setTarget(chosen) end
        end
    end))";

void testTargets(const Content& content, const WorldMap& map) {
    for (const RaceLevel level : {RaceLevel::LEVEL_1, RaceLevel::LEVEL_4}) {
        std::printf("Six races of level %d with 13 riders and somebody every 200 m:\n", static_cast<int>(level) + 1);
        const Setting setting = {.level = level, .people = 200, .vehicles_per_km = 6};
        const Count usual = ride("their own choice", content, map, setting, COUNT_PEOPLE);
        const Count people = ride("people", content, map, setting, GO_FOR_PEOPLE);
        const Count nobody = ride("nobody", content, map, setting, GO_FOR_NOBODY);
        const Count one = ride("one rider", content, map, setting, GO_FOR_ONE);
        const auto downed = [](const Count& count) { return count.run_over + count.struck; };
        check(downed(people) > downed(usual) * 17 / 10, std::format("{} people are hit instead of {}", downed(people), downed(usual)));
        check(people.struck > usual.struck, "and more of them by blows");
        check(usual.blows > 0 && nobody.blows == 0 && nobody.swings == 0 && nobody.person_blows == 0, "with nobody as the target they never strike");
        check(one.blows_on_chosen > usual.blows_on_chosen * 2, std::format("the chosen rider gets {} blows instead of {}", one.blows_on_chosen, usual.blows_on_chosen));
        for (const Count& count : {usual, people, nobody, one}) {
            check(count.told == count.run_over + count.struck + count.by_vehicle, "Lua hears of each person once");
        }
    }
}

// How many places or vehicles they passed, and how many of them close by.
struct Passes {
    int count = 0;
    int close = 0;
    int crashes = 0;

    void add(float metres_beside) {
        constexpr float CLOSE = 5;
        count++;
        close += metres_beside < CLOSE ? 1 : 0;
    }
    void addCrashes(const std::vector<RideEvent>& events) {
        crashes += static_cast<int>(std::ranges::count(events, RideEventKind::CRASH, &RideEvent::kind));
    }
    double closeShare() const { return count > 0 ? static_cast<double>(close) / count : 0; }
};

// Each rider gets the next place on their way as the target, first one at the left shoulder, then one at the right, and so on.
Passes passPlaces(const Content& content, const WorldMap& map, const Setting& setting, bool is_ordered) {
    constexpr float BETWEEN = 300;
    Race race(content, setting, "");
    const TrackPath& path = *race.world.content.tracks.find(race.world.track)->path;
    std::map<std::uint32_t, int> next;  // by the rider's index
    Passes passes;
    for (int step = 0; step < 100 * setting.steps_per_second; step++) {
        for (auto [id, rider] : race.world.riders) {
            int& number = next.try_emplace(id.index, 1).first->second;
            const float dist = static_cast<float>(number) * BETWEEN;
            if (dist > path.path_length - 50) {
                rider.orders.has_target = false;
                continue;
            }
            int node = 0;
            float t = 0;
            RR_pathPlaceAt(path, dist, 0, node, t);
            const PathNode& road = path.nodes[static_cast<std::size_t>(node)];
            const float offset = number % 2 == 0 ? roadWidth(road.right_width) : -roadWidth(road.left_width);
            if (rider.info.node_dist + rider.info.t * rider.info.node_length >= dist) {
                passes.add(std::fabs(rider.path.road_offset - offset));
                number++;
                continue;
            }
            const Vec2f middle = RR_bezier2Point(path.nodeCurve(node), t);
            const Vec2f to_left = RR_bezier2Normal(path.nodeCurve(node), t);
            rider.orders.has_target = is_ordered;
            rider.orders.target = {.kind = AimKind::PLACE, .place = {middle.x - to_left.x * offset, middle.y - to_left.y * offset, 0}};
        }
        race.step(map);
        passes.addCrashes(race.events);
    }
    return passes;
}

// The target is the nearest vehicle ahead, until they are beside it.
Passes passVehicles(const Content& content, const WorldMap& map, const Setting& setting, bool is_ordered) {
    constexpr float AHEAD = 150;
    Race race(content, setting, "");
    std::map<std::uint32_t, VehicleId> targets;  // by the rider's index
    Passes passes;
    for (int step = 0; step < 100 * setting.steps_per_second; step++) {
        for (auto [id, rider] : race.world.riders) {
            const Vec2f pos = RR_vec3ToVec2(rider.machine.body.pos);
            const Vec2f way = RR_vec3ToVec2(rider.machine.forward_axis);
            VehicleId& target = targets[id.index];
            if (const Vehicle* const vehicle = race.world.vehicles.find(target)) {
                const Vec2f to = RR_vec2Sub(RR_vec3ToVec2(vehicle->body.pos), pos);
                if (RR_vec2Dot(to, way) > 0) {
                    continue;
                }
                passes.add(std::fabs(way.x * to.y - way.y * to.x));
            }
            target = {};
            float nearest = AHEAD;
            for (const auto [vehicle_id, vehicle] : race.world.vehicles) {
                const Vec2f to = RR_vec2Sub(RR_vec3ToVec2(vehicle.body.pos), pos);
                const float dist = std::hypot(to.x, to.y);
                if (vehicle.is_driving && dist < nearest && RR_vec2Dot(to, way) > 0.95f * dist) {
                    nearest = dist;
                    target = vehicle_id;
                }
            }
            rider.orders.has_target = is_ordered && target;
            rider.orders.target = target ? Aim{.kind = AimKind::VEHICLE, .vehicle = target} : Aim{};
        }
        race.step(map);
        passes.addCrashes(race.events);
    }
    return passes;
}

// They only have to ride up to these.
void testPlacesAndVehicles(const Content& content, const WorldMap& map) {
    std::puts("Places at the road's edges and vehicles as targets, three races each:");
    using Pass = Passes (*)(const Content&, const WorldMap&, const Setting&, bool);
    for (const auto& [what, pass] : {std::pair<const char*, Pass>("places", passPlaces), {"vehicles", passVehicles}}) {
        Passes sums[2];
        for (const TrackNumber track : {TRACK_BAYSIDE, TRACK_CAKEWALK, TRACK_THE_EDGE}) {
            for (const bool is_ordered : {false, true}) {
                const Passes one = pass(content, map, {.track = track, .vehicles_per_km = 9}, is_ordered);
                sums[is_ordered].count += one.count;
                sums[is_ordered].close += one.close;
                sums[is_ordered].crashes += one.crashes;
            }
        }
        const auto& [usual, ordered] = sums;
        check(usual.count > 100 && ordered.count > 100 && ordered.closeShare() > usual.closeShare() * 1.5,
              std::format("{}: {} of {} passed within 5 m instead of {} of {}; {} crashes instead of {}", what, ordered.close, ordered.count, usual.close, usual.count, ordered.crashes, usual.crashes));
    }
}

// What race.addPerson and the functions of a person do on a real road.
void testPeople(const Content& content, const WorldMap& map) {
    const TrackPath& path = *content.tracks.find(baseId(TRACK_BAYSIDE))->path;
    const Vec2f place = RR_bezier2Point(path.nodeCurve(12), 0.5f);
    const std::string script = std::format("events.onRaceStart(function() local x, y = {:.2f}, {:.2f}\n"
                                           "race.addPerson({{ x = x, y = y, stays = true }}) race.addPerson({{ x = x + 1, y = y, stays = true }}) race.addPerson({{ x = x + 2, y = y, runs = true }}) end)\n"
                                           "events.onStep(function() if race.step() == 25 then race.people()[2].knockDown({{ y = 4 }}) end end)", place.x, place.y);
    Race race(content, {.riders = 1}, script);
    const auto person = [&](std::uint32_t index) -> const Person& { return *race.world.people.find(race.world.people.idAt(index)); };
    race.step(map);
    race.step(map);
    const Vec3f first = person(0).body.pos, second = person(1).body.pos, third = person(2).body.pos;
    for (int i = 0; i < 25 * 3; i++) {
        race.step(map);
    }
    std::printf("      one stays (%.2f m away), one falls (%.2f m away, their head points up by %.2f), one runs (%.2f m away)\n", RR_vec3Distance(person(0).body.pos, first),
                RR_vec3Distance(person(1).body.pos, second), person(1).body.axes.z.z, RR_vec3Distance(person(2).body.pos, third));
    check(person(0).isUpright() && RR_vec3Distance(person(0).body.pos, first) < 0.2f, "somebody who stays");
    check(person(1).state == PersonState::DOWN && std::fabs(person(1).body.axes.z.z) < 0.5f && std::fabs(person(1).body.pos.z - second.z) < 2, "somebody who was knocked down lies on the road");
    check(person(2).isUpright() && RR_vec3Distance(person(2).body.pos, third) > 3, "somebody who runs");
    check(isWhole(race.world, map), "that can be sent");

    // The road is up to hundreds of metres higher than the 0 that they come with.
    for (const TrackNumber track : {TRACK_BAYSIDE, TRACK_CAKEWALK, TRACK_BRIDGE_TOLL, TRACK_RUSH_HOUR, TRACK_TWISTYLAND, TRACK_THE_EDGE}) {
        Race many(content, {.track = track, .riders = 1, .people = 50}, "");
        const std::size_t added = many.world.people.size();
        many.step(map);
        many.step(map);
        int upright = 0;
        for (const auto [id, each] : many.world.people) {
            upright += each.isUpright() ? 1 : 0;
        }
        check(static_cast<std::size_t>(upright) == added, std::format("{} of {} people stand on the ground", upright, added));
    }
}

// Saved and loaded in the middle of the orders, it goes on the same without any script: as the other PCs and replays ride it.
void testRebuilt(const Content& content, const WorldMap& map) {
    const std::string mixed = R"(
        events.onRaceStart(function()
            for i = 1, 6 do race.addPerson({ x = 5 * i, y = 40, stays = true }) race.addPerson({ x = 5 * i, y = 60, runs = true, heading = 45 * i }) end
        end)
        events.onStep(function()
            for i, rider in ipairs(race.riders()) do
                if i % 5 == 0 then rider.setTarget(false)
                elseif i % 5 == 1 then rider.setTarget(race.riders()[2])
                elseif i % 5 == 2 then rider.setTarget({ x = 0, y = 0, z = 0 })
                else rider.setTarget(rider.nearestPerson({ ahead = 250 })) end
            end
        end))";
    for (const int steps_per_second : {25, 60}) {
        Race race(content, {.track = TRACK_CAKEWALK, .level = RaceLevel::LEVEL_4, .people = 60, .vehicles_per_km = 9, .steps_per_second = steps_per_second}, mixed);
        bool is_same = true;
        int with_target = 0, live = 0;
        for (int i = 0; i < 8; i++) {
            for (int step = 0; step < 251; step++) {
                race.step(map);
            }
            for (const auto [id, rider] : race.world.riders) {
                with_target += rider.orders.has_target ? 1 : 0;
                live += rider.orders.has_target && rider.orders.target.kind == AimKind::PERSON && rider.body.attack.attacking ? 1 : 0;
            }
            World loaded;
            loaded.content = content;
            for (const auto& [key, part] : partsOf(race.world)) {
                is_same = is_same && setPart(loaded, key, part);
            }
            is_same = is_same && isWhole(loaded, map);
            World copy = race.world;
            std::vector<RideEvent> events;
            for (World* const world : {&copy, &loaded}) {
                for (int step = 0; step < 300; step++) {
                    events.clear();
                    stepRace(*world, map, {}, events);
                }
            }
            is_same = is_same && partsOf(copy) == partsOf(loaded);
        }
        check(is_same && with_target > 50, std::format("at {} steps a second a race saved 8 times with {} targets in it, {} of them during a blow at somebody, goes on the same to the last bit", steps_per_second, with_target, live));
    }
}

// Per step, with so many people and riders.
void testCost(const Content& content, const WorldMap& map) {
    const auto measure = [&](const std::string& script) {
        Race race(content, {.riders = 63, .people = 11, .steps_per_second = 60}, script);
        double spent = 0;
        constexpr int STEPS = 300;
        for (int i = 0; i < STEPS; i++) {
            race.events.clear();
            stepRace(race.world, map, {}, race.events);
            const auto begin = std::chrono::steady_clock::now();
            race.script_steps.run(*race.scripts, race.world, {}, race.events);
            spent += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count();
        }
        std::printf("      %d riders, %d people: ", static_cast<int>(race.world.riders.size()), static_cast<int>(race.world.people.size()));
        return spent / STEPS;
    };
    const double empty = measure("events.onStep(function() end)");
    std::printf("an empty onStep %.3f ms\n", empty);
    const double people = measure("events.onStep(function() local all = race.people() end)");
    std::printf("race.people() once a step %.3f ms\n", people);
    const double nearest = measure("events.onStep(function() for _, rider in ipairs(race.riders()) do local person = rider.nearestPerson() end end)");
    std::printf("rider.nearestPerson() for each rider %.3f ms\n", nearest);
    const double near = measure("events.onStep(function() for _, rider in ipairs(race.riders()) do local list = race.peopleNear(rider, 50) end end)");
    std::printf("race.peopleNear(rider, 50) for each rider %.3f ms\n", near);
    check(people < 5 && nearest < 5 && near < 5, "all that is far less than a step of 16 ms has");
}

}  // namespace

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    addLogListener([](const LogRecord& record) {
        if (record.category == "lua") {
            check(false, std::string(record.message));
        }
    });
    if (std::string(TEST_ROM).empty()) {
        std::puts("skipped: no ROM");
        return finishTest("cpu_targets_test");
    }
    const std::optional<Assets> assets = loadAssets(readWholeFile(TEST_ROM));
    expect(assets.has_value(), "the ROM gives its assets");
    if (assets) {
        const Content content = raceContent(*assets);
        testTargets(content, assets->world);
        testPlacesAndVehicles(content, assets->world);
        testPeople(content, assets->world);
        testRebuilt(content, assets->world);
        testCost(content, assets->world);
    }
    return finishTest("cpu_targets_test");
}
