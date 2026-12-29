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

struct Race {
    World world;
    const WorldMap& map;
    RiderId ann;
    std::unique_ptr<RaceScripts> scripts;
    ScriptSteps steps;
    std::vector<RideEvent> events;  // of all steps

    Race(const Content& content, const WorldMap& world_map, const std::vector<Mod>& mods, int computer_riders = 0, float per_km = 0) : map(world_map) {
        world.content = content;
        world.rules.computer_riders.count = computer_riders;
        world.rules.vehicles_per_km = per_km;
        if (!mods.empty()) {
            scripts = makeLuaScripts();
            std::string problem;
            check(scripts->load(mods, world, problem), "it loads " + problem);
        }
        expect(startRace(world, baseId(TRACK_BAYSIDE)), "a race");
        ann = addRider(world, "Ann", content.bikes[0].id, RiderControl::PLAYER);
        steps.raceBegins();
    }
    Rider& rider() { return *world.riders.find(ann); }
    float distance() { return trackPosOf(world, rider()).dist; }
    void step(const RiderInput& input) {
        std::vector<RiderInput> inputs(world.riders.slotCount());
        inputs[ann.index] = input;
        std::vector<RideEvent> now;
        stepRace(world, map, inputs, now);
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
            local car, drives = rider.seat()
            if car then
                assert(drives and not rider.isOnBike() and rider.enter(car, { camera_distance = 9, camera_height = 2 }) and rider.enter(car))
                assert(not pcall(rider.enter, car, { camera_distance = -1 }) and not pcall(rider.enter, rider))
                car.setEngineSound(false)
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
    Race race(content, map, modsWith(""));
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
        testNobodyDrives(content, assets->world);
        testOnline(content, assets->world);
    }
    return finishTest("driving_test");
}
