// What scripts hear and do about cars: hits that are told once, and the road rager of docs/modding.md in a real race. Needs the ROM for
// the second part.
#include "session.hpp"

#include <cmath>
#include <cstdio>
#include <format>
#include <fstream>
#include <iterator>
#include <set>

#include "../assets/read_file.hpp"
#include "../road_input.hpp"
#include "assets/asset_names.hpp"
#include "assets/assets.hpp"
#include "game/cars/car_signals.hpp"
#include "game/cars/car_tires.hpp"
#include "game/cars/free_cars.hpp"
#include "game/cars/vehicle_hits.hpp"
#include "game/race/race_content.hpp"
#include "game/race/race_step.hpp"
#include "game/traffic/spawn.hpp"
#include "mods/lua_console.hpp"
#include "net/script_steps.hpp"
#include "net/world_parts.hpp"

namespace {

constexpr int RATE = 25;

RideEvent hitOf(RideEventKind kind, VehicleId vehicle, RiderId rider, float strength) {
    RideEvent event;
    event.kind = kind;
    event.vehicle = vehicle;
    event.rider = rider;
    event.strength = strength;
    return event;
}

void testHits() {
    World world;
    world.rules.steps_per_second = RATE;
    const RiderId ann = {0, 1}, bo = {1, 1};
    const VehicleId taxi = {0, 1}, truck = {1, 1};
    VehicleHits hits;
    const auto step = [&](const std::vector<RideEvent>& events) {
        world.step++;
        return hits.step(world, events);
    };
    const RideEvent touch = hitOf(RideEventKind::HIT_VEHICLE, taxi, ann, 50);
    const std::vector<VehicleHit> first = step({touch, hitOf(RideEventKind::RIDER_HIT_VEHICLE, taxi, ann, 400)});
    expect(first.size() == 1 && first[0].strength == 400 && first[0].rider == ann, "a bike and its rider are one hit, the harder one");
    std::size_t more = 0;
    for (int i = 0; i < 100; i++) {
        more += step({touch}).size();
    }
    expect(more == 0, "as long as they touch no other");
    expect(step({touch, hitOf(RideEventKind::HIT_VEHICLE, taxi, bo, 5)}).size() == 1, "but one of somebody else");
    expect(step({hitOf(RideEventKind::HIT_VEHICLE, taxi, ann, 5000)}).size() == 1 && step({hitOf(RideEventKind::HIT_VEHICLE, taxi, ann, 20000)}).empty(), "and a much harder one, not in each step");
    for (int i = 0; i < RATE; i++) {
        step({});
    }
    expect(step({touch}).size() == 1, "a second later it is another hit");
    RideEvent crash = hitOf(RideEventKind::HIT_VEHICLE, taxi, {}, 700);
    crash.other_vehicle = truck;
    const std::vector<VehicleHit> both = step({crash});
    expect(both.size() == 2 && both[0].vehicle == taxi && both[0].other_vehicle == truck && both[1].vehicle == truck && both[1].other_vehicle == taxi && !both[0].rider, "of two vehicles each is hit");
    expect(step({crash}).empty() && step({hitOf(RideEventKind::HIT_WALL, {}, ann, 700), hitOf(RideEventKind::BLOW_ON_THING, {}, ann, 700)}).empty(), "a wall is no vehicle");
}

void testSignals() {
    World world;
    world.rules.steps_per_second = RATE;
    Vehicle car;
    honk(world, car, 0.001f);
    expect(isHonking(world, car), "however short, it is a horn");
    world.step++;
    expect(!isHonking(world, car) && !canHaveSiren(car), "for that long");
    car.is_free = true;
    expect(tireSlideOf(car).rear == 0 && tireSlideOf(car).front == 0, "tires that roll");
    car.state.motion.slide = 8;
    car.state.motion.controls.has_handbrake = true;
    expect(tireSlideOf(car).rear == 1 && tireSlideOf(car).front == 0, "with the handbrake only the rear ones slide");
    car.state.motion.controls = {};
    expect(tireSlideOf(car).rear == 1 && tireSlideOf(car).front == 1, "all when it drifts");
    car.is_free = false;
    expect(tireSlideOf(car).rear == 0, "and never in the traffic");
}

// The guide's script, as it is printed there.
std::string roadRager() {
    std::ifstream file(OR64_MODDING_GUIDE);
    const std::string guide(std::istreambuf_iterator<char>(file), {});
    const std::size_t start = guide.find("    local angry = {}");
    const std::size_t end = guide.find("\n\nThere are four steps", start);
    expect(start != std::string::npos && end != std::string::npos, "the guide has it");
    return guide.substr(start, end - start);
}

struct Told {
    std::vector<std::uint32_t> checksums;
    int chases = 0, honks = 0, given_back = 0, most_free = 0;
};

std::unique_ptr<RaceScripts> loadScript(World& world, const std::string& code) {
    Mod mod;
    mod.info.id = "rager";
    mod.info.version = 1;
    mod.files["main.lua"] = code;
    Mod base;
    base.info.id = "base";
    std::unique_ptr<RaceScripts> scripts = makeLuaScripts();
    std::string problem;
    check(scripts->load({base, mod}, world, problem), "it loads " + problem);
    return scripts;
}

Told rideWithRager(const Content& content, const WorldMap& map, int steps_per_second) {
    World world;
    world.content = content;
    world.rules.steps_per_second = steps_per_second;
    world.rules.vehicles_per_km = 30;
    world.rules.computer_riders.count = 12;
    const std::unique_ptr<RaceScripts> scripts = loadScript(world, roadRager());
    expect(startRace(world, baseId(TRACK_BAYSIDE)), "a race");
    const RiderId ann = addRider(world, "Ann", content.bikes[0].id, RiderControl::PLAYER);
    ScriptSteps steps;
    steps.raceBegins();
    Told told;
    std::vector<RideEvent> events;
    std::set<std::uint32_t> free_ones;
    for (int i = 0; i < 90 * steps_per_second; i++) {
        std::vector<RiderInput> inputs(world.riders.slotCount());
        world.riders.find(ann)->control = RiderControl::COMPUTER;  // rides along, so that the traffic comes
        for (auto [id, rider] : world.riders) {  // in the lane of those who come towards them, and without looking
            rider.orders.has_offset = true;
            rider.orders.offset = -2.75f;
            rider.orders.dodges = false;
        }
        events.clear();
        stepRace(world, map, inputs, events);
        steps.run(*scripts, world, {}, events);
        tidyWorld(world);
        int now_free = 0;
        for (const auto [id, car] : world.vehicles) {
            now_free += car.is_free ? 1 : 0;
            const bool is_known = free_ones.contains(id.index);
            told.chases += car.is_free && !is_known && car.orders.task == CarTask::CHASE ? 1 : 0;
            // Sooner or later they are in a lane: that is for free_cars_test.
            const bool is_calm = !car.is_free || car.orders.task == CarTask::REJOIN;
            told.given_back += is_known && is_calm ? 1 : 0;
            told.honks += isHonking(world, car) ? 1 : 0;
            if (!is_calm) {
                free_ones.insert(id.index);
            } else {
                free_ones.erase(id.index);
            }
        }
        told.most_free = std::max(told.most_free, now_free);
        if (i % 25 == 0) {
            told.checksums.push_back(checksumOf(partsOf(world)));
        }
    }
    expect(isWhole(world, map), "another PC would take this race");
    return told;
}

void testRoadRager(const Content& content, const WorldMap& map) {
    for (const int rate : {17, 25, 60}) {
        const Told told = rideWithRager(content, map, rate);
        check(told.chases > 0 && told.honks > 0 && told.given_back > 0,
              std::format("{} steps a second: {} drivers get angry, up to {} at once, {} calm down again, honking in {} steps", rate, told.chases, told.most_free, told.given_back, told.honks));
        if (rate == 25) {
            expect(rideWithRager(content, map, rate).checksums == told.checksums, "the same again gives the same race");
        }
    }
}

// In the traffic and beside it, without saying how high: on hills, on a circuit behind its first lap, and behind the end of a track.
void testNewCars(const Content& content, const WorldMap& map) {
    for (const TrackNumber track : {TRACK_MILK_RUN, TRACK_BRIDGE_TOLL, TRACK_DOUBLE_EIGHT}) {
        World world;
        world.content = content;
        world.rules.vehicles_per_km = 0;
        world.rules.computer_riders.count = 0;
        const TrackPath& path = *content.tracks.find(baseId(track))->path;
        const bool is_circuit = path.start != 0;
        const std::unique_ptr<RaceScripts> scripts = loadScript(world, std::format(R"(
            events.onRaceStart(function()
                local along = race.addVehicle({{ model = "base:model_car_taxi", distance = {} }})
                local x, y = along.position()
                race.addVehicle({{ model = "base:model_car_taxi", x = x, y = y }})
                assert((race.addVehicle({{ model = "base:model_car_taxi", distance = 1e5 }}) ~= nil) == {})
            end))", path.path_length / 2, is_circuit));
        expect(startRace(world, baseId(track)), "a race");
        addRider(world, "Ann", content.bikes[0].id, RiderControl::PLAYER);
        ScriptSteps steps;
        steps.raceBegins();
        std::vector<RideEvent> events;
        for (int i = 0; i < 2 * world.rules.steps_per_second; i++) {
            events.clear();
            stepRace(world, map, std::vector<RiderInput>(world.riders.slotCount()), events);
            steps.run(*scripts, world, {}, events);
            tidyWorld(world);
        }
        int on_ground = 0;
        for (const auto [id, car] : world.vehicles) {
            const float ground = std::max(car.obj[0].z, car.obj[1].z) / GROUND_UNITS_PER_METRE;
            on_ground += !car.off_world && std::fabs(car.body.pos.z - ground) < 0.5f && std::fabs(car.offset) < 15 ? 1 : 0;
        }
        check(on_ground == (is_circuit ? 3 : 2) && static_cast<int>(world.vehicles.size()) == on_ground, std::format("{}: {} of {} new cars are on the ground at the road", baseId(track).text(), on_ground, world.vehicles.size()));
        expect(isWhole(world, map), "another PC would take this race");
    }
}

// What a mod author would try first, all in one race: a car that flees, a taxi that drives to a place, one that follows, one that turns
// round, one that stops at the side, one that goes round in circles, and a police car that is sent after somebody.
const std::string DRIVERS = R"(
    local target, taxi, fleeing, follower, turner, parked, circles, cop
    local goal, circles_from, turned_from
    local function add(model, distance, oncoming) return race.addVehicle({ model = "base:model_car_" .. model, distance = distance, oncoming = oncoming }) end
    local function away(a, b)
        local x, y = a.position()
        local to_x, to_y = b.position()
        return math.sqrt((x - to_x) ^ 2 + (y - to_y) ^ 2)
    end
    local function seen(name, is_so)
        if is_so and not shared[name] then
            shared[name] = race.time() + 0.001
        end
    end
    events.onRaceStart(function()
        target = race.riders()[1]
        local place = add("taxi", 900)
        local x, y, z = place.position()
        goal = { x = x, y = y, z = z }
        race.removeVehicle(place)
        taxi = add("taxi", 300)
        taxi.goTo(goal)
        fleeing = add("taxi", target.distance() + 60)
        fleeing.flee(target, { distance = 200 })
        follower = add("taxi", target.distance() + 100)
        follower.follow(taxi, { distance = 30 })
        turner = add("taxi", 1200)
        turned_from = turner.heading()
        turner.drive()
        turner.turnRound()
        parked = add("taxi", 1500)
        parked.stop()
        cop = add("police", target.distance() + 30)
        assert(cop.startChase(target) and cop.isChasing() and cop.chaseTarget() == target and cop.hasSiren())
        x, y, z = target.position()
        circles = race.addVehicle({ model = "base:model_car_taxi", x = x, y = y + 25, z = z, heading = 90 })
        circles.setControls({ throttle = 1, steer = 1 })
        circles_from = { x = x, y = y + 25 }
        shared.turned = 0
    end)
    events.onChaseStart(function(event) if event.vehicle == cop then seen("chase_start", true) end end)
    events.onChaseEnd(function(event) if event.vehicle == cop then shared.is_over = event.reason == ChaseEnd.GAVE_UP seen("chase_end", true) end end)
    local last_heading, has_asked = 90, false
    events.onStep(function()
        local task, whom, is_done = taxi.task()
        assert(task == CarTask.GO_TO)
        seen("taxi_arrived", is_done)
        if is_done then
            local x, y = taxi.position()
            shared.taxi_away = math.sqrt((x - goal.x) ^ 2 + (y - goal.y) ^ 2)
        end
        task, whom, is_done = fleeing.task()
        if is_done and not shared.fled then shared.fled_to = away(fleeing, target) end
        seen("fled", is_done)
        if shared.fled and not has_asked then  -- the same again begins anew
            has_asked = true
            fleeing.flee(target, { distance = 200 })
            task, whom, is_done = fleeing.task()
            assert(task == CarTask.FLEE and not is_done)
        end
        shared.flees = not is_done
        task, whom, is_done = follower.task()
        seen("followed", is_done)
        if shared.taxi_arrived and race.time() > shared.taxi_arrived + 10 and not shared.follower_away then shared.follower_away = away(follower, taxi) end
        seen("turned_round", turner.task() == CarTask.DRIVE)
        task, whom, is_done = parked.task()
        seen("parked", is_done)
        seen("cop_free", cop.isFree())
        seen("cop_back", shared.chase_end and not cop.isFree() and not cop.hasSiren())
        shared.cop_nearest = math.min(shared.cop_nearest or 1000, away(cop, target))
        local heading = circles.heading()
        shared.turned = shared.turned + math.abs((heading - last_heading + 180) % 360 - 180)
        last_heading = heading
        local x, y = circles.position()
        shared.circles_away = math.max(shared.circles_away or 0, math.sqrt((x - circles_from.x) ^ 2 + (y - circles_from.y) ^ 2))
    end)
)";

void testDrivers(const Content& content, const WorldMap& map) {
    World world;
    world.content = content;
    world.rules.vehicles_per_km = 0;
    world.rules.computer_riders.count = 0;
    const std::unique_ptr<RaceScripts> scripts = loadScript(world, DRIVERS);
    expect(startRace(world, baseId(TRACK_BAYSIDE)), "a race");
    const RiderId ann = addRider(world, "Ann", content.bikes[0].id, RiderControl::PLAYER);
    ScriptSteps steps;
    steps.raceBegins();
    std::vector<RideEvent> events;
    for (int i = 0; i < 100 * world.rules.steps_per_second; i++) {
        world.riders.find(ann)->control = i < 60 * world.rules.steps_per_second ? RiderControl::PLAYER : RiderControl::COMPUTER;
        events.clear();
        stepRace(world, map, std::vector<RiderInput>(world.riders.slotCount()), events);
        steps.run(*scripts, world, {}, events);
        tidyWorld(world);
    }
    const auto number = [&](const char* name) {
        const auto found = world.shared_values.find(*TextId::parse(std::format("rager:{}", name)));
        const double* const value = found != world.shared_values.end() ? std::get_if<double>(&found->second) : nullptr;
        return value != nullptr ? *value : -1;
    };
    const auto isTrue = [&](const char* name) { return world.shared_values[*TextId::parse(std::format("rager:{}", name))] == SharedValue(true); };
    check(number("taxi_arrived") > 0 && number("taxi_away") >= 0 && number("taxi_away") < 3, std::format("a taxi arrives after {:.1f} s, {:.1f} m from the place", number("taxi_arrived"), number("taxi_away")));
    check(number("followed") > 0 && std::fabs(number("follower_away") - 30) < 7, std::format("one stays {:.1f} m behind it", number("follower_away")));
    check(number("fled") > 0 && number("fled_to") >= 200 && !isTrue("flees"), std::format("one flees {:.1f} m far", number("fled_to")));
    check(number("turned_round") > 0 && number("parked") > 0, std::format("one turns round in {:.1f} s, one stands at the side after {:.1f} s", number("turned_round"), number("parked")));
    check(number("turned") > 3 * 360, std::format("one goes round {:.1f} times, up to {:.0f} m from where it began", number("turned") / 360, number("circles_away")));
    check(number("chase_start") > 0 && number("cop_free") > 0 && number("cop_nearest") < 6 && isTrue("is_over") && number("cop_back") > 0,
          std::format("a police car turns round for a rider behind it, gets within {:.1f} m, gives up after {:.1f} s and is in the traffic again {:.1f} s later", number("cop_nearest"),
                      number("chase_end"), number("cop_back") - number("chase_end")));
}

}  // namespace

int main(int argument_count, char** arguments) {
    startTests(argument_count, arguments);
    testHits();
    testSignals();
    if (std::string(TEST_ROM).empty()) {
        std::puts("skipped: no ROM");
        return finishTest("car_mods_test");
    }
    const std::optional<Assets> assets = loadAssets(readWholeFile(TEST_ROM));
    expect(assets.has_value(), "the ROM gives its assets");
    if (assets) {
        const Content content = raceContent(*assets);
        testNewCars(content, assets->world);
        testDrivers(content, assets->world);
        testRoadRager(content, assets->world);
    }
    return finishTest("car_mods_test");
}
