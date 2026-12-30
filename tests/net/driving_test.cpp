// Riders who sit in something, by the scripts of docs/modding.md: a player gets into the nearest car, drives, gets out and finishes, and
// flies a helicopter that is an object. Online a player with a delay does both. Needs the ROM.
#include "session.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <format>
#include <fstream>
#include <iterator>

#include "../assets/read_file.hpp"
#include "../road_input.hpp"
#include "assets/asset_names.hpp"
#include "assets/assets.hpp"
#include "debug/log.hpp"
#include "game/cars/car_signals.hpp"
#include "game/cars/free_cars.hpp"
#include "game/race/race_content.hpp"
#include "game/race/race_step.hpp"
#include "game/race/racer_info.hpp"
#include "game/things/motion.hpp"
#include "game/things/moving_object.hpp"
#include "game/things/seats.hpp"
#include "game/traffic/spawn.hpp"
#include "mods/mod_archive.hpp"
#include "mods/race_scripts.hpp"
#include "net/script_steps.hpp"
#include "net/world_parts.hpp"
#include "replay/replay.hpp"
#include "replay/replay_file.hpp"

namespace {

constexpr int RATE = 25;
constexpr std::size_t GET_IN = 0, HORN = 1, UP = 2, DOWN = 3, FLY = 4;  // the buttons of the guide's mod

// As they are printed there: that for cars and that for the helicopter.
std::string guideScripts() {
    std::ifstream file(OR64_MODDING_GUIDE);
    const std::string guide(std::istreambuf_iterator<char>(file), {});
    const std::size_t chapter = guide.find("\n## Driving and flying\n");
    const std::size_t car = guide.find("    events.onStep(function()", chapter);
    const std::size_t car_end = guide.find("\n\nA vehicle drives", car);
    const std::size_t helicopter = guide.find("    local helicopter\n", car_end);
    const std::size_t helicopter_end = guide.find("\n\n- `loose", helicopter);
    expect(chapter != std::string::npos && helicopter_end != std::string::npos, "the guide has them");
    return "local MODEL = 'base:model_cow_spotted'\n" + guide.substr(car, car_end - car) + "\n" + guide.substr(helicopter, helicopter_end - helicopter);
}

std::vector<Mod> modsWith(const std::string& more) {
    Mod mod = testMod("my_mod", 1, "");
    mod.files["main.lua"] = guideScripts() + "\n" + more;
    for (const char* const id : {"get_in", "horn", "up", "down", "fly"}) {
        ModInput& input = mod.inputs.emplace_back();
        input.id = id;
        input.label_key = "my_mod.button";
    }
    return {testMod("base", 1, ""), mod};
}

RiderInput pressing(RiderInput input, std::size_t button) {
    input.mod_buttons.press(button);
    return input;
}

// Fails the test for each error in a script.
class ScriptErrors {
public:
    ScriptErrors() : m_listener(addLogListener([this](const LogRecord& record) { m_text += record.category == "lua" ? std::string(record.message) + "\n" : ""; })) {}
    ~ScriptErrors() {
        removeLogListener(m_listener);
        check(m_text.empty(), "no errors in the script " + m_text);
    }
    ScriptErrors(const ScriptErrors&) = delete;
    ScriptErrors& operator=(const ScriptErrors&) = delete;

private:
    std::string m_text;
    int m_listener;
};

std::vector<PartKey> changedParts(const WorldParts& before, const WorldParts& now) {
    std::vector<PartKey> changed;
    for (const auto& [key, part] : now) {
        const auto old = before.find(key);
        if (old == before.end() || old->second != part) {
            changed.push_back(key);
        }
    }
    for (const auto& [key, part] : before) {
        if (!now.contains(key)) {
            changed.push_back(key);
        }
    }
    return changed;
}

struct Race {
    World world;
    const WorldMap& map;
    RiderId ann;
    std::unique_ptr<RaceScripts> scripts;
    ScriptSteps steps;
    std::vector<RideEvent> events;  // of all steps
    ReplayRecorder* recorder = nullptr;
    WorldParts before;  // after the last step's physics; what is another now, a script or the test has changed

    Race(const Content& content, const WorldMap& world_map, const std::vector<Mod>& mods, int computer_riders = 0, float per_km = 0, TrackNumber track = TRACK_BAYSIDE, GameMode mode = GameMode::THRASH) : map(world_map) {
        world.content = content;
        world.rules.computer_riders.count = computer_riders;
        world.rules.vehicles_per_km = per_km;
        world.rules.mode = mode;
        if (!mods.empty()) {
            scripts = makeLuaScripts();
            std::string problem;
            check(scripts->load(mods, world, problem), "it loads " + problem);
        }
        expect(startRace(world, baseId(track)), "a race");
        ann = addRider(world, "Ann", content.bikes[0].id, RiderControl::PLAYER);
        steps.raceBegins();
    }
    Rider& rider() { return *world.riders.find(ann); }
    float distance() { return trackPosOf(world, rider()).dist; }
    void step(const RiderInput& input) {
        std::vector<RiderInput> inputs(world.riders.slotCount());
        inputs[ann.index] = input;
        std::vector<RideEvent> now;
        if (recorder != nullptr) {
            recorder->beginStep(world, inputs, changedParts(before, partsOf(world)), false);
        }
        stepRace(world, map, inputs, now);
        if (recorder != nullptr) {
            recorder->endStep(now);
            before = partsOf(world);
        }
        if (scripts) {
            steps.run(*scripts, world, {}, now);
        }
        events.insert(events.end(), now.begin(), now.end());
        tidyWorld(world);
    }
    void rest(float seconds) {
        for (int i = 0; i < static_cast<int>(seconds * RATE); i++) {
            step({});
        }
    }
    // Along the road, until that is over or they have finished.
    void ride(float seconds) {
        for (int i = 0; i < static_cast<int>(seconds * RATE) && !rider().info.finished; i++) {
            step(roadInput(world, rider(), 0));
        }
    }
    void press(std::size_t button) {
        step(pressing({}, button));
        step({});
    }
    VehicleId addCar(std::uint8_t kind, float ahead = 5.5f) {
        const Body& bike = rider().machine.body;
        return addFreeCar(world, kind, RR_vec3Add(bike.pos, RR_vec3Scale(bike.axes.x, ahead)), bike.euler.z);
    }
};

void testDrive(const Content& content, const WorldMap& map) {
    std::puts("In a car, and out again:");
    const ScriptErrors errors;
    Race race(content, map, modsWith(R"(
        local last
        events.onStep(function()
            local rider = race.riders()[1]
            local car, drives, is_vehicle = rider.seat()
            if car then
                assert(drives and is_vehicle and not rider.isOnBike() and rider.enter(car, { camera_distance = 9, camera_height = 2 }) and rider.enter(car))
                assert(not pcall(rider.enter, car, { camera_distance = -1 }) and not pcall(rider.enter, rider))
                car.setEngineSound(false)
                car.setValues({ grip = 2 })
                car.setValues({ steering = 1.5 })
                assert(car.values().grip == 2 and car.values().steering == 1.5 and car.values().power == 1)
                assert(not pcall(car.setValues, { grip = 0 }) and not pcall(car.setValues, { gravity = 1 }) and car.values().grip == 2)
                shared.throttle = math.max(shared.throttle or 0, rider.controls().throttle)
                last = car
            elseif last then
                assert(not rider.leave())
                last.setEngineSound(true)
                last = nil
            end
        end))"));
    race.rest(6);
    const VehicleId car = race.addCar(0);
    race.rest(1);
    const float health = race.rider().machine.health;
    race.press(GET_IN);
    expect(isSeated(race.rider()) && driverOf(race.world, car) == race.ann, "Ann is in the car");
    const float from = race.distance();
    float fastest = 0;
    for (int i = 0; i < 40; i++) {
        race.ride(1);
        fastest = std::max(fastest, race.rider().machine.speedometer);
    }
    const Vehicle& driven = *race.world.vehicles.find(car);
    check(isSeated(race.rider()) && fastest > 15 && race.distance() > from + 300, std::format("and drives {:.0f} m, up to {:.0f} m a second", race.distance() - from, fastest));
    expect(RR_vec3Distance(driven.body.pos, race.rider().machine.body.pos) < driven.height + 0.1f, "the race knows where she is");
    race.step(pressing({}, HORN));
    expect(isHonking(race.world, *race.world.vehicles.find(car)), "the horn");
    expect(driven.values == CarValues{.grip = 2, .steering = 1.5f}, "the car has the values that the script gave it");
    expect(isWhole(race.world, map), "another PC would take this race");

    RiderInput brakes;
    brakes.buttons.set(RideButton::BRAKE, true);
    for (int i = 0; i < 12 * RATE; i++) {
        race.step(brakes);
    }
    const Body& body = race.world.vehicles.find(car)->body;
    check(RR_vec3Dot(body.vel, body.axes.x) < -1, std::format("the brake stops it, and then it goes back at {:.1f} m a second", -RR_vec3Dot(body.vel, body.axes.x)));
    race.ride(4);
    race.press(GET_IN);
    race.rest(0.2f);
    expect(!isSeated(race.rider()) && race.rider().machine.rider_on && race.rider().machine.health == health, "out again, on a bike as good as before");
    race.rest(4);
    expect(race.rider().body.on_bike && RR_vec3Length(race.world.vehicles.find(car)->body.vel) < 0.5f, "she stays on it, and the car stands");
    race.ride(600);
    check(race.rider().info.finished, std::format("and she finishes after {:.0f} s", static_cast<float>(race.world.step) / RATE));
}

void testToTheEnd(const Content& content, const WorldMap& map) {
    std::puts("The whole race in a truck, and an end on the way:");
    const ScriptErrors errors;
    const std::vector<Mod> mods = modsWith("");
    std::uint8_t truck = 0;
    for (std::size_t i = 0; i < content.vehicles.size(); i++) {
        truck = content.vehicles[i].length > content.vehicles[truck].length ? static_cast<std::uint8_t>(i) : truck;
    }
    Race race(content, map, mods);
    race.rest(6);
    const VehicleId id = race.addCar(truck, 25);
    race.rest(1);
    Seat seat;
    seat.vehicle = id;
    expect(sitIn(race.world, race.rider(), seat), "she gets in");
    race.ride(900);
    check(race.rider().info.finished && race.rider().seat.vehicle == id, std::format("a truck of {:.0f} m finishes after {:.0f} s", content.vehicles[truck].length, static_cast<float>(race.world.step) / RATE));
    race.rest(10);
    expect(isSeated(race.rider()) && race.rider().machine.speedometer < 1, "and stands");
    expect(startRace(race.world, baseId(TRACK_BAYSIDE)), "the next race");
    race.rest(1);
    for (const auto [rider_id, rider] : race.world.riders) {
        expect(!isSeated(rider) && rider.machine.rider_on, "begins on the bike");
    }

    for (const int way : {0, 1, 2, 3, 4}) {
        Race other(content, map, mods);
        other.rest(6);
        const VehicleId car = other.addCar(0);
        other.rest(1);
        other.press(GET_IN);
        other.ride(12);
        expect(isSeated(other.rider()), "she drives");
        const Vec3f place = other.rider().machine.body.pos;
        switch (way) {
            case 0: removeVehicle(other.world, car); break;
            case 1: other.rider().body.launch_me = true; break;
            case 4: other.rider().wish = StateOrder::PUT_BACK; break;
            case 2: other.rider().control = RiderControl::COMPUTER; break;
            default: other.world.riders.remove(other.ann); break;
        }
        if (way == 3) {
            std::vector<RideEvent> none;
            for (int i = 0; i < 2 * RATE; i++) {
                stepRace(other.world, map, std::vector<RiderInput>(other.world.riders.slotCount()), none);
                tidyWorld(other.world);
            }
            expect(!driverOf(other.world, car) && isWhole(other.world, map), "she leaves the race, and the car stays");
            continue;
        }
        other.step({});
        const char* const what = way == 0 ? "the car is gone" : way == 1 ? "she falls" : way == 2 ? "the computer goes on for her" : "she is to be put back";
        check(!isSeated(other.rider()) && RR_vec3Distance(other.rider().machine.body.pos, place) < 8, std::string(what) + ": she is on her bike there");
        other.rest(8);
        expect(other.rider().body.on_bike && isWhole(other.world, map), "and rides on");
    }
}

void testHelicopter(const Content& content, const WorldMap& map) {
    std::puts("In a helicopter of Lua:");
    const ScriptErrors errors;
    Race race(content, map, modsWith("events.onStep(function() local thing, _, is_vehicle = race.riders()[1].seat() assert(is_vehicle == nil or not is_vehicle) assert((thing == nil) == (is_vehicle == nil)) end)"));
    race.rest(6);
    const ObjectId id = (*race.world.objects.begin()).id;
    const auto craft = [&]() -> const MovingObject& { return *race.world.objects.find(id); };
    const auto hold = [&](float seconds, RiderInput input, std::optional<std::size_t> button) {
        input = button ? pressing(input, *button) : input;
        for (int i = 0; i < static_cast<int>(seconds * RATE); i++) {
            race.step(input);
        }
    };
    const float ground = craft().pos.z;
    race.press(FLY);
    expect(race.rider().seat.object == id, "Ann sits in it");
    hold(10, {}, UP);
    hold(2, {}, {});
    const float high = craft().pos.z;
    hold(5, {}, {});
    check(high > ground + 40 && std::fabs(craft().pos.z - high) < 0.5f, std::format("it goes {:.0f} m up and hovers there", high - ground));
    const float before = headingOf(craft());
    hold(1, {.steer = 127}, {});
    expect(RR_angleDiff(headingOf(craft()), before) < -0.5f, "turns to the right");
    hold(1, {.steer = -127}, {});
    const float from = race.distance();
    for (int i = 0; i < 25 * RATE; i++) {
        race.step(roadInput(race.world, race.rider(), 0));
    }
    const Rotation rotation = rotationOf(craft());
    check(race.distance() > from + 400 && isSeated(race.rider()) && rotation.pitch <= 0, std::format("flies {:.0f} m along the race at {:.0f} m a second", race.distance() - from, race.rider().machine.speedometer));
    // Far beside the road, where a bike would have been put back long ago.
    race.step({});
    setHeading(race.world, race.rider(), headingOf(craft()) + PI / 2);
    hold(20, {.throttle = 255}, {});
    expect(isSeated(race.rider()) && isWhole(race.world, map), "and away from the road, and nobody is put back");
    hold(4, {}, {});
    hold(40, {}, DOWN);
    const float low = craft().pos.z;
    hold(2, {}, DOWN);
    check(std::fabs(craft().pos.z - low) < 1 && low < high - 5, "it lands on the ground, and doesn't go through it");
    race.press(FLY);
    race.rest(2);
    expect(!isSeated(race.rider()) && race.rider().body.on_bike, "she gets out and is on her bike");

    race.press(FLY);
    hold(8, {}, UP);
    const float drop = craft().pos.z;
    race.press(FLY);
    check(!isSeated(race.rider()) && race.rider().machine.body.pos.z > drop - 5, "who gets out up there falls from there");
    race.rest(20);
    expect(race.rider().body.on_bike && isWhole(race.world, map), "and goes on after that");
}

// Out of a car and into it at once, off the road, and by a script on the first day.
// Somebody's own body and bike as objects, and figures without a rider.
void testOffBike(const Content& content, const WorldMap& map) {
    std::puts("Off the bike:");
    const ScriptErrors errors;
    Mod mod = testMod("my_mod", 1, "");
    mod.files["main.lua"] = R"(
        local body, bike, cop
        local step = 0  -- since the countdown
        local function refuses(f, ...) assert(not pcall(f, ...)) end
        events.onStep(function()
            local ann = race.riders()[1]
            if race.phase() == RacePhase.COUNTDOWN then return end
            step = step + 1
            if step == 150 then
                body, bike = ann.leaveBike()
                assert(body.skin() == ann.skin() and body.model():find("base:model_rider_") == 1 and bike.model():find("base:model_bike_") == 1)
                assert(ann.leaveBike() == nil and not ann.isOnBike() and bike.isLoose() and ann.seat())
                body.setVelocity(3, 0, 8)
                body.setAnimation("base:anim_rider_sport_fall", { start = 0.5, speed = 2, stays = true })
                refuses(body.setAnimation, "my_mod:nothing")
                refuses(body.setSkin, 69)
                refuses(body.setSkin, 1.5)
                local x, y = ann.position()
                cop = race.addObject({ model = "base:model_rider_sport_man", x = x, y = y + 5, skin = 29 })
                assert(cop.skin() == 29) cop.setSkin(nil) assert(cop.skin() == nil) cop.setSkin(30)
            elseif step == 153 then
                -- The place is the middle of the body, and the feet are on the ground.
                local x, y, z = cop.position()
                local up = z - race.groundAt(x, y)
                assert(up > 0.4 and up < 1.2, up)
            elseif step == 200 then
                assert(ann.leave())
            elseif step == 205 then
                assert(not body.isInRace() and not bike.isInRace() and cop.isInRace() and ann.isOnBike())
            elseif step == 300 then
                body, bike = ann.leaveBike()
                race.removeObject(body)
            elseif step == 305 then
                assert(ann.isOnBike() and not bike.isInRace())
            end
        end))";
    Race race(content, map, {testMod("base", 1, ""), mod});
    const auto ride = [&](int steps) {
        for (int i = 0; i < steps; i++) {
            race.step(roadInput(race.world, race.rider(), 0));
        }
    };
    for (int i = 0; i < 20 * RATE && race.world.objects.size() == 0; i++) {
        ride(1);
    }
    ride(25);
    expect(race.world.objects.size() == 3 && isSeated(race.rider()) && isWhole(race.world, map), "the body, the bike and a figure are in the race");
    const MovingObject* const body = race.world.objects.find(race.rider().seat.object);
    check(body != nullptr && RR_vec3Distance(body->pos, race.rider().machine.body.pos) < 3, "and the rider is where the body is");
    World copy;
    copy.content = race.world.content;
    bool is_taken = startRace(copy, race.world.track);
    for (const auto& [key, part] : partsOf(race.world)) {
        is_taken = setPart(copy, key, part) && is_taken;
    }
    expect(is_taken && partsOf(copy) == partsOf(race.world), "another PC has the same");
    ride(150);
    expect(race.world.objects.size() == 1 && !isSeated(race.rider()) && race.rider().body.on_bike, "and on the bike again both are gone");
}

void testChanges(const Content& content, const WorldMap& map) {
    std::puts("Getting in and out:");
    const ScriptErrors errors;
    Race race(content, map, modsWith(R"(
        events.onStep(function()
            if race.step() == 200 then
                local car = race.vehicles()[1]
                local x, y, z = car.position()
                local cat = race.addRider({ name = "Cat", x = x, y = y, z = z, heading = 0, speed = 0 })
                assert(cat.enter(car))
            end
        end))"));
    race.rest(6);
    const VehicleId car = race.addCar(0);
    race.rest(3);
    RiderId cat;
    for (const auto [id, rider] : race.world.riders) {
        cat = rider.name == "Cat" ? id : cat;
    }
    const auto riderOf = [&](RiderId id) -> Rider& { return *race.world.riders.find(id); };
    expect(cat && riderOf(cat).seat.vehicle == car && riderOf(cat).seat.drives, "who joins the race gets into a car at once");
    Seat seat;
    seat.vehicle = car;
    expect(sitIn(race.world, race.rider(), seat) && !race.rider().seat.drives, "Ann sits beside Cat");
    race.rest(1);
    getOut(riderOf(cat), {});
    expect(sitIn(race.world, race.rider(), seat) && race.rider().seat.drives, "and takes the wheel in the step in which Cat leaves");
    race.step({});
    expect(driverOf(race.world, car) == race.ann && !isSeated(riderOf(cat)), "so she drives, and Cat is out");

    // One of the police who still waited by the road when a mod put them in a car.
    race.rest(4);  // Cat rides ahead
    race.rider().controls_filter = ControlsFilter::WAIT_FOR_LEADER;
    race.step({});
    expect(race.rider().controls_filter == ControlsFilter::NONE, "who waited for the leader may drive once they have passed");

    race.ride(20);
    const Bike& bike = race.rider().machine;
    const Vec3f& nose = race.world.vehicles.find(car)->body.axes.x;
    check(RR_vec3Dot(bike.level_side, nose) < 0.01f && RR_vec3Dot(bike.level_side, {-nose.y, nose.x, 0}) > 0.9f, "the race knows which way she looks");

    // Out again after a long time away from the path: on the road she is on it again, and the wrong way round the time begins now.
    // Only where several players race is a player put back for that.
    riderOf(cat).control = RiderControl::PLAYER;
    constexpr float LONG_AGO = 1;
    race.step({});
    race.rider().path.off_since = LONG_AGO;
    Vec3f place = bike.body.pos;
    getOut(race.rider(), {});
    race.step({});
    expect(race.rider().path.off_since < 0 && RR_vec3Distance(bike.body.pos, place) < 8, "on the road she stays where she got out");

    expect(sitIn(race.world, race.rider(), seat), "in again");
    setVelocity(race.world, race.rider(), {});
    setHeading(race.world, race.rider(), RR_angleWrap(headingOf(race.rider()) + PI));  // so she isn't on the path again
    race.rider().path.off_since = LONG_AGO;
    getOut(race.rider(), {});
    race.step({});
    int steps = 0;
    for (place = bike.body.pos; RR_vec3Distance(bike.body.pos, place) < 10 && steps < 20 * RATE; steps++) {
        place = bike.body.pos;
        race.step({});
    }
    check(steps > 3 * RATE && steps < 8 * RATE, std::format("and the wrong way round she is put back after {:.1f} s, not at once", static_cast<float>(steps) / RATE));
    expect(isWhole(race.world, map), "another PC would take this race");
}

void testReplay(const Content& content, const WorldMap& map) {
    std::puts("Watched again:");
    const ScriptErrors errors;
    Race race(content, map, modsWith(""), 4, 6);
    ReplayRecorder recorder;
    race.recorder = &recorder;
    race.rest(6);
    race.addCar(0);
    race.rest(1);
    race.press(GET_IN);
    const bool drives = isSeated(race.rider());
    race.ride(20);
    race.press(GET_IN);
    race.rest(3);
    race.press(FLY);
    const bool flies = isSeated(race.rider());
    for (int i = 0; i < 15 * RATE; i++) {
        race.step(pressing(roadInput(race.world, race.rider(), 0), UP));
    }
    race.press(FLY);
    race.rest(10);
    expect(drives && flies && !isSeated(race.rider()), "a race by car, in the air and by bike");
    const std::optional<Replay> replay = unpackReplay(packReplay(recorder.take()));
    expect(replay.has_value(), "its file can be read");
    if (!replay) {
        return;
    }
    // From the beginning, and from each place that one can jump to.
    int jumps = 0;
    bool is_right = true;
    World shown;
    shown.content = content;
    for (std::size_t from = 0; from < replay->steps.size(); from++) {
        if (!replay->steps[from].is_whole) {
            continue;
        }
        jumps++;
        // In the World of the last one, as when somebody jumps while they watch.
        for (std::size_t i = from; i < replay->steps.size(); i++) {
            is_right = is_right && beginReplayStep(shown, map, replay->steps[i]);
            std::vector<RideEvent> events;
            stepRace(shown, map, replay->steps[i].inputs, events);
        }
        is_right = is_right && partsOf(shown) == race.before;
    }
    // What was there later isn't there any more after a jump back.
    addObject(shown, 0, {}, 0);
    is_right = is_right && beginReplayStep(shown, map, replay->steps[0]) && shown.objects.size() == 0;
    check(is_right && jumps > 3, std::format("goes as the race did, from {} places on", jumps));
}

void testBusted(const Content& content, const WorldMap& map) {
    std::puts("Arrested in a car:");
    const ScriptErrors errors;
    Race race(content, map, modsWith(""), 3, 6);
    race.rest(6);
    race.addCar(0);
    race.rest(1);
    race.press(GET_IN);
    race.ride(10);
    expect(isSeated(race.rider()), "she drives");
    race.rider().wish = StateOrder::BUST;
    race.step({});
    expect(race.rider().info.busted && std::ranges::count(race.events, RideEventKind::BUSTED, &RideEvent::kind) == 1, "she is out of the race");
    race.rest(20);
    check(!isSeated(race.rider()) && isWhole(race.world, map), "and out of the car");
}

void testLaps(const Content& content, const WorldMap& map) {
    std::puts("Three laps in a car:");
    const ScriptErrors errors;
    Race race(content, map, modsWith(""), 0, 0, TRACK_DOUBLE_EIGHT, GameMode::THREE_LAPS);
    race.rest(6);
    const VehicleId car = race.addCar(0);
    race.rest(1);
    race.press(GET_IN);
    const int first = race.rider().info.lap;
    race.ride(900);
    const Rider& rider = race.rider();
    const int laps = std::abs(rider.info.lap - first);
    check(rider.info.finished && rider.seat.vehicle == car && laps >= 2, std::format("she finishes after {:.0f} s, the lap changed by {}", static_cast<float>(race.world.step) / RATE, laps));
}

// One that a mod moves goes through walls, which is up to the mod; a loose one doesn't. Nobody may come to harm but the riders.
void testCollisions(const Content& content, const WorldMap& map) {
    std::puts("An object flies into things:");
    const auto kind = static_cast<int>(std::ranges::find(map.object_kinds, *TextId::parse("base:model_cow_spotted"), &ObjectKind::model) - map.object_kinds.begin());
    for (const bool is_loose : {true, false}) {
        for (const int target : {0, 1, 2}) {  // a building, a car, a rider
            Race race(content, map, {}, target == 2 ? 1 : 0);
            race.rest(6);
            const Body& own = race.rider().machine.body;
            Vec3f goal = own.pos;
            Vec3f way = own.axes.x;
            float wall_height = 0;
            if (target == 0) {
                float nearest = 1e9f;
                for (const WorldCell& cell : map.cells) {
                    for (const Wall& wall : cell.walls) {
                        const Vec3f middle = RR_vec3Scale(RR_vec3Add(wall.a, wall.b), 0.5f);
                        const float distance = RR_vec3Distance(middle, own.pos);
                        if (wall.kind != WallKind::TRIANGLE && wall.height > 6 && RR_vec3Distance(wall.a, wall.b) > 8 && distance < nearest) {
                            nearest = distance;
                            goal = middle;
                            way = {wall.b.y - wall.a.y, wall.a.x - wall.b.x, 0};
                            wall_height = wall.height;
                        }
                    }
                }
                RR_vec3Normalize(way);
            } else if (target == 1) {
                race.addCar(0, 15);
                race.rest(1);
                goal = race.world.vehicles.find((*race.world.vehicles.begin()).id)->body.pos;
            }
            const float height = target == 0 ? wall_height * 0.4f : 0.3f;
            const Vec3f start = RR_vec3Add(goal, RR_vec3Add(RR_vec3Scale(way, -12), {0, 0, height}));
            const ObjectId id = addObject(race.world, kind, start, std::atan2(way.y, way.x));
            Seat seat;
            seat.object = id;
            if (target != 2) {
                expect(sitIn(race.world, race.rider(), seat), "she sits in it");
            }
            MovingObject& object = *race.world.objects.find(id);
            object.is_loose = is_loose;
            object.gravity = 0;
            object.vel = RR_vec3Scale(way, 40);
            bool is_fine = true;
            float farthest = 0;
            for (int i = 0; i < 4 * RATE; i++) {
                if (!is_loose) {
                    object.vel = RR_vec3Scale(way, i < RATE ? 40.0f : -40.0f);  // through it, and back
                }
                race.step({});
                is_fine = is_fine && isWhole(race.world, map) && std::isfinite(RR_vec3Length(object.pos)) && std::isfinite(RR_vec3Length(race.rider().machine.body.pos));
                farthest = i < RATE ? RR_maxF(farthest, RR_vec3Dot(RR_vec3Sub(object.pos, start), way)) : farthest;
            }
            const auto hits = std::ranges::count(race.events, id, &RideEvent::object);
            const char* const what = target == 0 ? "a building" : target == 1 ? "a car" : "a rider";
            check(is_fine && (target == 0 ? (farthest < 20) == is_loose : hits > 0), std::format("{} into {}: {:.0f} m far in the first second, {} hits", is_loose ? "loose" : "moved by a mod", what, farthest, hits));
        }
    }
}

// A mod that nobody uses, and none.
void testNobodyDrives(const Content& content, const WorldMap& map) {
    std::vector<std::uint32_t> ends;
    std::vector<Mod> only_cars = modsWith("");
    std::string& script = only_cars[1].files["main.lua"];
    script.resize(script.find("    local helicopter\n"));
    for (const std::vector<Mod>& mods : {std::vector<Mod>(), only_cars}) {
        Race race(content, map, mods, 8, 12);
        race.ride(60);
        ends.push_back(checksumOf(partsOf(race.world)));
    }
    expect(ends[0] == ends[1], "without a driver the race is the same to the last bit");
}

void testOnline(const Content& content, const WorldMap& map) {
    std::puts("Online, 100 ms there and back and 5 in 100 packets lost:");
    const ScriptErrors errors;
    HostSettings settings = raceSettings(3, baseId(TRACK_BAYSIDE));
    settings.content = content;
    settings.map = &map;
    settings.race.rules.vehicles_per_km = 9;
    settings.mods = modsWith(R"(
        local given = {}
        events.onRaceStart(function() given = {} end)
        events.onStep(function()
            for _, rider in ipairs(race.riders()) do
                if rider.control() == RiderControl.PLAYER and not given[rider.name()] then
                    given[rider.name()] = true
                    local x, y, z = rider.position()
                    race.addVehicle({ model = "base:model_car_taxi", x = x + 5.5 * math.cos(math.rad(rider.heading())), y = y + 5.5 * math.sin(math.rad(rider.heading())), z = z, heading = rider.heading() })
                end
            end
        end))");
    for (Mod& mod : settings.mods) {
        mod = unpackMod(packMod(mod)).value();
    }
    settings.make_scripts = makeLuaScripts;
    const std::vector<Mod> mods = settings.mods;
    Session session(settings, FAR_NETWORK);
    for (const char* const name : {"Ann", "Bob"}) {
        JoinSettings how;
        how.names = {name};
        how.bike = content.bikes[0].id;
        how.mods = mods;
        how.make_scripts = makeLuaScripts;
        how.network = FAR_NETWORK;
        session.join(std::move(how));
    }
    session.idle(8);
    session.run(0.2, [](TestClient&, std::size_t) { return pressing({}, GET_IN); });
    session.idle(2);
    TestClient& ann = *session.clients()[0];
    TestClient& bob = *session.clients()[1];
    const auto seatOf = [&](const World& world) { return world.riders.find(ann.client->localRiders()[0])->seat.vehicle; };
    const VehicleId car = seatOf(session.host().world());
    expect(car && seatOf(ann.client->world()) == car && seatOf(bob.client->world()) == car, "Ann is in a car, for all");

    // How long until each PC shows that she drives off.
    const auto speedIn = [&](const World& world) {
        const Vehicle* const driven = world.vehicles.find(car);
        return driven != nullptr ? RR_vec3Dot(driven->body.vel, driven->body.axes.x) : 0;
    };
    const float rolls = speedIn(session.host().world()) + 0.3f;  // on a slope
    const double begins = session.now();
    double own = 0, host = 0, other = 0;
    while (session.now() < begins + 2 && other == 0) {
        session.run(FRAME_SECONDS, [](TestClient&, std::size_t) { return RiderInput{.throttle = 255}; });
        const double now = session.now() - begins;
        own = own == 0 && speedIn(ann.client->world()) > rolls ? now : own;
        host = host == 0 && speedIn(session.host().world()) > rolls ? now : host;
        other = other == 0 && speedIn(bob.client->world()) > rolls ? now : other;
    }
    check(own > 0 && host > own + 0.04 && own < 0.15, std::format("her car moves after {:.0f} ms, on the host after {:.0f}, on Bob's PC after {:.0f}", own * 1000, host * 1000, other * 1000));

    const ClientStats before = ann.client->race().stats();
    session.run(40, [&](TestClient& test_client, std::size_t player) {
        const Rider* const rider = test_client.rider(player);
        return rider != nullptr && rider->is_active ? roadInput(test_client.client->world(), *rider, rider->machine.racer.index % 2 == 0 ? 2.0f : -2.0f) : RiderInput{};
    });
    const ClientStats after = ann.client->race().stats();
    const Rider& driver = *session.host().world().riders.find(ann.client->localRiders()[0]);
    check(trackPosOf(session.host().world(), driver).dist > 300, std::format("she drives {:.0f} m, and is corrected {} times, by {:.2f} m at most", trackPosOf(session.host().world(), driver).dist, after.own_corrections - before.own_corrections, after.largest_own));
    session.checkAgreement();
    session.run(0.2, [](TestClient&, std::size_t) { return pressing({}, GET_IN); });
    session.idle(2);
    expect(!seatOf(session.host().world()) && !seatOf(ann.client->world()) && !seatOf(bob.client->world()), "and out again, for all");

    // What Lua moves on the host.
    session.run(0.2, [&](TestClient& test_client, std::size_t) { return &test_client == &ann ? pressing({}, FLY) : RiderInput{}; });
    session.idle(2);
    const auto riderIn = [&](const World& world) -> const Rider& { return *world.riders.find(ann.client->localRiders()[0]); };
    const ObjectId craft = riderIn(session.host().world()).seat.object;
    expect(craft && riderIn(ann.client->world()).seat.object == craft, "Ann is in the helicopter");
    const float height = positionOf(*ann.client->world().objects.find(craft)).z;
    const double lifts = session.now();
    double rises = 0;
    while (session.now() < lifts + 2 && rises == 0) {
        session.run(FRAME_SECONDS, [&](TestClient& test_client, std::size_t) { return &test_client == &ann ? pressing({}, UP) : RiderInput{}; });
        rises = positionOf(*ann.client->world().objects.find(craft)).z > height + 0.05f ? session.now() - lifts : 0;
    }
    check(rises > 0, std::format("it rises on her PC after {:.0f} ms", rises * 1000));
    const ClientStats grounded = ann.client->race().stats();
    session.run(10, [&](TestClient& test_client, std::size_t) { return &test_client == &ann ? pressing({.steer = 40, .throttle = 255}, UP) : RiderInput{}; });
    const ClientStats flown = ann.client->race().stats();
    std::printf("      in 10 s it is corrected %llu times, by %.2f m in the middle\n", flown.own_corrections - grounded.own_corrections,
                (flown.total_own - grounded.total_own) / static_cast<double>(std::max<std::uint64_t>(flown.own_corrections - grounded.own_corrections, 1)));
    // While it flies the script changes it after every step, and a checksum would be of just before or just after that.
    session.run(0.2, [&](TestClient& test_client, std::size_t) { return &test_client == &ann ? pressing({}, FLY) : RiderInput{}; });
    session.idle(12);
    session.checkAgreement();
    expect(isWhole(session.host().world(), map), "every PC would take this race");

    // Bob's PC hears nothing for a while, and then of the whole race anew.
    const auto objects = [](const TestClient& test_client) { return test_client.client->world().objects.size(); };
    expect(objects(bob) > 0, "Bob sees the helicopter");
    bob.is_stalled = true;
    session.idle(8);
    removeObject(const_cast<World&>(session.host().world()), craft);
    session.idle(4);
    bob.is_stalled = false;
    session.idle(8);
    check(session.host().world().objects.size() == 0 && objects(ann) == 0 && objects(bob) == 0, "what went meanwhile is gone for him too");
    session.checkAgreement();
}

}  // namespace

int main(int argument_count, char** arguments) {
    startTests(argument_count, arguments);
    if (std::string(TEST_ROM).empty()) {
        std::puts("skipped: no ROM");
        return finishTest("driving_test");
    }
    const std::optional<Assets> assets = loadAssets(readWholeFile(TEST_ROM));
    expect(assets.has_value(), "the ROM gives its assets");
    if (assets) {
        const Content content = raceContent(*assets);
        testDrive(content, assets->world);
        testToTheEnd(content, assets->world);
        testHelicopter(content, assets->world);
        testOffBike(content, assets->world);
        testChanges(content, assets->world);
        testReplay(content, assets->world);
        testBusted(content, assets->world);
        testLaps(content, assets->world);
        testCollisions(content, assets->world);
        testNobodyDrives(content, assets->world);
        testOnline(content, assets->world);
    }
    return finishTest("driving_test");
}
