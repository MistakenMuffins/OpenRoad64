// Vehicles of any model, and what scripts can ask about the world: a mod builds a train out of the game's models, lets it drive beside the
// race and over the road, and a car on the crossing tells that it was hit. Needs the ROM.
#include "session.hpp"

#include <cmath>
#include <cstdio>
#include <format>

#include "../assets/read_file.hpp"
#include "../moving_glb.hpp"
#include "assets/asset_names.hpp"
#include "assets/assets.hpp"
#include "game/race/race_content.hpp"
#include "game/race/race_step.hpp"
#include "mods/race_scripts.hpp"
#include "net/script_steps.hpp"
#include "net/world_parts.hpp"

namespace {

const std::string TRAIN = R"(
    content.addVehicle("train:engine", { model = "base:model_train_engine", like = "base:model_car_taxi" })
    content.addVehicle("train:boxcar", { model = "base:model_train_boxcar", like = "train:engine" })
    content.addVehicle("train:tanker", { model = "base:model_train_tanker", like = "train:engine", mass = 12000 })
    content.addVehicle("train:caboose", { model = "base:model_train_caboose", like = "train:engine" })
    content.addVehicle("train:tram", { model = "train:model_tram", height = 3, mass = 9000 })
    local KINDS = { "train:engine", "train:boxcar", "train:tanker", "train:caboose" }
    local LENGTHS = { 16, 11.2, 11.2, 9.7 }
)";

// The engine drives by itself, and each wagon follows the one before it.
const std::string ON_THE_ROAD = R"(
    events.onRaceStart(function()
        local at, before = 700, nil
        for i, kind in ipairs(KINDS) do
            local wagon = race.addVehicle({ model = kind, distance = at })
            assert(wagon.model() == kind)
            wagon.setOrders({ most_speed = 15, minds_others = false })
            if before then
                wagon.follow(before, { distance = (LENGTHS[i] + LENGTHS[i - 1]) / 2 + 1 })
            else
                wagon.drive()
            end
            before = wagon
            at = at - LENGTHS[i] / 2 - (LENGTHS[i + 1] or 0) / 2 - 1
        end
    end)
)";

// All of it with setControls: straight over the road, each wagon as fast as it takes to stay behind the one before it.
const std::string OVER_THE_ROAD = R"(
    local train, taxi, line = {}, nil, nil
    local function findCrossing()
        for at = 300, 9000, 20 do
            local x, y, z, heading = race.trackPoint(at)
            if not x then return nil end
            local way = math.rad(heading + 90)
            local is_level = true
            for metres = -90, 60, 5 do
                local height = race.groundAt(x + math.cos(way) * metres, y + math.sin(way) * metres, z + 3)
                is_level = is_level and height ~= nil and math.abs(height - z) < 3
            end
            local function beside(metres) return { x = x + math.cos(way) * metres, y = y + math.sin(way) * metres, z = z + 3 } end
            if is_level and race.isWayFree(beside(-90), beside(60)) then
                return { x = x, y = y, z = z, heading = heading + 90, along_x = math.cos(way), along_y = math.sin(way) }
            end
        end
    end
    local function along(wagon)
        local x, y = wagon.position()
        return (x - line.x) * line.along_x + (y - line.y) * line.along_y, (y - line.y) * line.along_x - (x - line.x) * line.along_y
    end
    events.onRaceStart(function()
        line = assert(findCrossing(), "no place for a crossing")
        local at = -35
        for i, kind in ipairs(KINDS) do
            train[i] = race.addVehicle({ model = kind, x = line.x + line.along_x * at, y = line.y + line.along_y * at, z = line.z, heading = line.heading })
            at = at - LENGTHS[i] / 2 - (LENGTHS[i + 1] or 0) / 2 - 1
        end
        taxi = race.addVehicle({ model = "base:model_car_taxi", x = line.x, y = line.y, z = line.z, heading = line.heading - 90 })
        taxi.setControls({ handbrake = true })
    end)
    events.onStep(function()
        for i, wagon in ipairs(train) do
            local place, aside = along(wagon)
            local x, y = wagon.position()
            local wanted = 12
            if i > 1 then
                local gap = along(train[i - 1]) - place - (LENGTHS[i] + LENGTHS[i - 1]) / 2
                shared.widest = math.max(shared.widest or 0, gap)
                shared.narrowest = math.min(shared.narrowest or 100, gap)
                wanted = train[i - 1].speed() + (gap - 1) * 2
            end
            local turned = (wagon.heading() - line.heading + 180) % 360 - 180
            local faster = wanted - wagon.speed()
            wagon.setControls({ throttle = math.max(0, math.min(1, faster)), brake = math.max(0, math.min(1, -faster / 3)), steer = math.max(-1, math.min(1, turned / 10 + aside / 5)) })
            shared.aside = math.max(shared.aside or 0, math.abs(aside))
            shared["place_" .. i] = place
        end
    end)
    events.onVehicleHit(function(event)
        if event.vehicle == taxi and event.other_vehicle == train[1] then
            shared.taxi_hit = math.max(shared.taxi_hit or 0, event.strength)
        end
    end)
)";

const std::string QUESTIONS = R"(
    events.onRaceStart(function()
        local worst = 0
        for at = 10, 2000, 50 do
            for _, side in ipairs({ -3, 0, 2 }) do
                local x, y, z = race.trackPoint(at, side)
                local distance, offset = race.trackPlace(x, y)
                worst = math.max(worst, math.abs(distance - at), math.abs(offset - side))
                local height, surface = race.groundAt(x, y, z)
                assert(math.abs(height - z) < 1 and surface ~= Surface.BUILDING)
            end
        end
        shared.worst = worst
        assert(race.trackPoint(900000) == nil and race.groundAt(1000000, -1000000) == nil)
        local x, y, z = race.trackPoint(500)
        assert(race.isWayFree({ x = x, y = y, z = z + 1 }, { x = x, y = y, z = z + 50 }))
        local is_free, met_x, met_y, met_z = race.isWayFree({ x = x, y = y, z = z + 50 }, { x = x, y = y, z = z - 50 })
        assert(not is_free and math.abs(met_z - z) < 1, met_z)
        local rider = race.riders()[1]
        local trees = race.treesNear({ x = x, y = y, z = z }, 3000)
        assert(#trees > 0 and trees[1].height > 0 and trees[1].model:sub(1, 11) == "base:model_")
        for i = 2, #trees do
            local one, other = trees[i - 1], trees[i]
            assert((one.x - x) ^ 2 + (one.y - y) ^ 2 + (one.z - z) ^ 2 <= (other.x - x) ^ 2 + (other.y - y) ^ 2 + (other.z - z) ^ 2 + 1, "the nearest first")
        end
        assert(#race.treesNear({ x = trees[1].x, y = trees[1].y, z = trees[1].z }, 0.01) >= 1 and #race.treesNear({ x = 1000000, y = 0 }, 10) == 0)
        assert(race.isWayFree(rider, rider))
        race.isWayFree({ x = -1000000, y = 1000000 }, { x = 1000000, y = -1000000 })
        -- Where the ground is on two levels both are found.
        local bridges = 0
        for at = 10, 5000, 10 do
            local x, y, z = race.trackPoint(at)
            if not x then break end
            local top = race.groundAt(x, y)
            local low = race.groundAt(x, y, -200)
            if top - low > 4 then
                bridges = bridges + 1
                assert(race.groundAt(x, y, low + 1) == low)
                assert(not race.isWayFree({ x = x, y = y, z = top + 2 }, { x = x, y = y, z = low + 1 }))
            end
        end
        shared.bridges = bridges
        for _, call in ipairs({
            function() race.groundAt(0 / 0, 1) end, function() race.groundAt(1) end, function() race.trackPoint(-5) end, function() race.trackPoint(1 / 0) end,
            function() race.trackPlace(1, "a") end, function() race.isWayFree({ x = 0 / 0 }, rider) end,
            function() content.addVehicle("train:late", { model = "base:model_train_engine" }) end }) do
            assert(not pcall(call))
        end
    end)
)";

struct TrainRace {
    World world;
    std::unique_ptr<RaceScripts> scripts = makeLuaScripts();
    ScriptSteps steps;
    const WorldMap& map;

    TrainRace(const Content& content, const WorldMap& of, const TextId& track, const std::string& code, float vehicles_per_km = 0) : map(of) {
        world.content = content;
        world.rules.computer_riders.count = 0;
        world.rules.vehicles_per_km = vehicles_per_km;
        Mod base, mod;
        base.info.id = "base";
        mod.info.id = "train";
        mod.info.version = 1;
        mod.files["main.lua"] = TRAIN + code;
        mod.files["models/model_tram.glb"] = movingGlb({{"body", -1, {2, 0, 0}, 5}}, "");
        std::string problem;
        check(scripts->load({base, mod}, world, problem), "the mod loads " + problem);
        expect(startRace(world, track), "a race");
        addRider(world, "Ann", content.bikes[0].id, RiderControl::PLAYER);
        steps.raceBegins();
    }
    void run(float seconds, bool with_scripts = true) {
        std::vector<RideEvent> events;
        for (int i = 0; i < static_cast<int>(seconds * static_cast<float>(world.rules.steps_per_second)); i++) {
            events.clear();
            stepRace(world, map, std::vector<RiderInput>(world.riders.slotCount()), events);
            if (with_scripts) {
                steps.run(*scripts, world, map.zones, events);
            }
            tidyWorld(world);
        }
    }
    double shared(const char* name) const {
        const auto found = world.shared_values.find(*TextId::parse(std::format("train:{}", name)));
        const double* const value = found != world.shared_values.end() ? std::get_if<double>(&found->second) : nullptr;
        return value != nullptr ? *value : -1;
    }
};

void testQuestions(const Content& content, const WorldMap& map) {
    for (const TrackNumber track : {TRACK_BAYSIDE, TRACK_BRIDGE_TOLL}) {
        TrainRace race(content, map, baseId(track), QUESTIONS);
        race.run(0.2f);
        check(race.shared("bridges") >= 0 && race.shared("worst") < 1, std::format("{}: places on the track are found again within {:.2f} m, {} of them on or below a bridge", baseId(track).text(), race.shared("worst"), race.shared("bridges")));
    }
}

void testKinds(const Content& content) {
    const std::vector<VehicleModel>& own = content.vehicles;
    TrainRace race(content, *content.map, baseId(TRACK_BAYSIDE), "");
    const AddedVehicle& engine = *race.world.content.added_vehicles.find(*TextId::parse("train:engine"));
    const AddedVehicle& caboose = *race.world.content.added_vehicles.find(*TextId::parse("train:caboose"));
    const AddedVehicle& tram = *race.world.content.added_vehicles.find(*TextId::parse("train:tram"));
    check(tram.like.width == 5 && tram.like.height == 3 && tram.mass == 9000 && std::fabs(std::fabs(tram.foot.y) - 4.5f) < 0.01f, "one from a mod's own file");
    check(engine.like.length == 16 && std::fabs(engine.like.width - 2.6f) < 0.01f && std::fabs(caboose.foot.x - 17.95f) < 0.01f,
          std::format("the engine is {:.2f} x {:.2f} x {:.2f} m and has {:.0f} kg", engine.like.length, engine.like.width, engine.like.height, engine.mass));
    expect(race.world.content.vehicles.size() == own.size() && checksumOf(race.world.content) != checksumOf(content), "the traffic has as many to pick from, and everybody needs the mod");
}

// The original's traffic is the same with a mod that adds kinds as without.
void testTraffic(const Content& content, const WorldMap& map) {
    constexpr float VEHICLES_PER_KM = 20;
    TrainRace with(content, map, baseId(TRACK_BAYSIDE), "", VEHICLES_PER_KM);
    (*with.world.riders.begin()).value.control = RiderControl::COMPUTER;
    World without;
    without.content = content;
    without.rules.computer_riders.count = 0;
    without.rules.vehicles_per_km = VEHICLES_PER_KM;
    expect(startRace(without, with.world.track), "a race without the mod");
    addRider(without, "Ann", content.bikes[0].id, RiderControl::COMPUTER);
    std::vector<RideEvent> events;
    for (int i = 0; i < 20 * without.rules.steps_per_second; i++) {
        stepRace(without, map, std::vector<RiderInput>(without.riders.slotCount()), events);
        tidyWorld(without);
    }
    with.run(20);
    WorldParts parts = partsOf(with.world), own_parts = partsOf(without);
    check(without.vehicles.size() > 0 && parts == own_parts, std::format("the race and its {} cars are the same with the mod as without", without.vehicles.size()));
}

void testOnTheRoad(const Content& content, const WorldMap& map) {
    TrainRace race(content, map, baseId(TRACK_BAYSIDE), ON_THE_ROAD);
    float widest = 0, narrowest = 1000, aside = 0, tilt = 1;
    const auto watch = [&] {
        const Vehicle* before = nullptr;
        for (const auto [id, wagon] : race.world.vehicles) {
            if (before != nullptr) {
                const float gap = RR_vec3Distance(before->body.pos, wagon.body.pos) - (before->length + wagon.length) * 0.5f;
                widest = std::max(widest, gap);
                narrowest = std::min(narrowest, gap);
            }
            aside = std::max(aside, std::fabs(wagon.offset));
            tilt = std::min(tilt, wagon.body.axes.z.z);
            before = &wagon;
        }
    };
    race.run(5);
    const auto engineDist = [&] {
        for (const auto [id, engine] : race.world.vehicles) {
            return engine.dist;
        }
        return 0.0f;
    };
    const float from = engineDist();
    for (int i = 0; i < 40; i++) {
        race.run(0.5f);
        watch();
    }
    const float driven = engineDist() - from;
    check(race.world.vehicles.size() == 4 && driven > 100 && tilt > 0.8f,
          std::format("on the road: {:.0f} m in 20 s, {:.1f} to {:.1f} m between the wagons, up to {:.1f} m from the middle of the road, upright to {:.2f}", driven, narrowest, widest, aside, tilt));
    expect(isWhole(race.world, map), "another PC would take this race");

    TrainRace late(content, map, race.world.track, ON_THE_ROAD);
    expect(checksumOf(late.world.content) == checksumOf(race.world.content), "whoever comes later knows the same kinds");
    const WorldParts parts = partsOf(race.world);
    bool is_taken = true;
    for (const auto& [key, part] : parts) {
        is_taken = setPart(late.world, key, part) && is_taken;
    }
    expect(is_taken && partsOf(late.world) == parts, "and has the same race then");
    race.run(10, false);
    late.run(10, false);
    expect(partsOf(late.world) == partsOf(race.world), "which goes on the same");
}

void testOverTheRoad(const Content& content, const WorldMap& map) {
    TrainRace race(content, map, baseId(TRACK_BAYSIDE), OVER_THE_ROAD);
    race.run(14);
    check(race.shared("taxi_hit") > 0, std::format("a taxi on the crossing is hit, with a strength of {:.0f}", race.shared("taxi_hit")));
    check(race.shared("place_4") > 10, std::format("all of the train is over the road after 14 s: the engine is {:.0f} m behind it, the last wagon {:.0f} m; {:.1f} to {:.1f} m between them, up to {:.1f} m beside the line",
                                                 race.shared("place_1"), race.shared("place_4"), race.shared("narrowest"), race.shared("widest"), race.shared("aside")));
    expect(isWhole(race.world, map), "another PC would take this race");
}

// The ends of a long one are solid too: they are further away than the original looks for what a bike can touch.
void testLongOne(const Content& content, const WorldMap& map) {
    TrainRace race(content, map, baseId(TRACK_BAYSIDE), R"(
        content.addVehicle("train:long", { model = "base:model_train_flatbed", length = 60, height = 3 })
        local rider
        events.onRaceStart(function()
            rider = race.riders()[1]
            shared.hits = 0
        end)
        local wagon
        events.onStep(function()
            if race.time() > 1 and not wagon then
                local x, y = rider.position()
                local distance, side = race.trackPlace(x, y)
                local x, y, z, heading = race.trackPoint(distance + 45, side)
                wagon = race.addVehicle({ model = "train:long", x = x, y = y, z = z, heading = heading })
                wagon.setControls({ throttle = 1, reverse = true })
            end
        end)
        events.onVehicleHit(function(event)
            if event.rider == rider then
                local x, y = wagon.position()
                local rider_x, rider_y = rider.position()
                shared.hits = shared.hits + 1
                shared.away = shared.away or math.sqrt((x - rider_x) ^ 2 + (y - rider_y) ^ 2)
            end
        end)
    )");
    race.run(15);
    check(race.shared("hits") > 0 && race.shared("away") > 25, std::format("a wagon of 60 m drives backwards into a rider who stands: {} hits, the first with its middle {:.1f} m away", race.shared("hits"), race.shared("away")));
}

}  // namespace

int main(int argument_count, char** arguments) {
    startTests(argument_count, arguments);
    if (std::string(TEST_ROM).empty()) {
        std::puts("skipped: no ROM");
        return finishTest("trains_test");
    }
    const std::optional<Assets> assets = loadAssets(readWholeFile(TEST_ROM));
    expect(assets.has_value(), "the ROM gives its assets");
    if (assets) {
        const Content content = raceContent(*assets);
        testKinds(content);
        testTraffic(content, assets->world);
        testQuestions(content, assets->world);
        testOnTheRoad(content, assets->world);
        testOverTheRoad(content, assets->world);
        testLongOne(content, assets->world);
    }
    return finishTest("trains_test");
}
