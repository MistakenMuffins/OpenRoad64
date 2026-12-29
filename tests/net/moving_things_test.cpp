// What mods do to riders, vehicles, people and objects with nothing but places and speeds: does the physics that is there go on with it,
// is nothing broken whatever numbers a script gives, and is it the same race for all online? Needs the ROM.
#include "session.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <format>

#include "../assets/read_file.hpp"
#include "../road_input.hpp"
#include "assets/asset_names.hpp"
#include "assets/assets.hpp"
#include "game/cars/free_cars.hpp"
#include "game/core/angles.hpp"
#include "game/people/spawn.hpp"
#include "game/race/race_content.hpp"
#include "game/race/race_step.hpp"
#include "game/race/racer_info.hpp"
#include "game/cars/car_driver.hpp"
#include "game/things/object_hits.hpp"
#include "debug/log.hpp"
#include "mods/mod_archive.hpp"
#include "game/things/motion.hpp"
#include "game/things/taken_things.hpp"
#include "mods/race_scripts.hpp"
#include "net/script_steps.hpp"
#include "net/world_parts.hpp"

namespace {

constexpr int RATE = 25;
constexpr int COW = 0x7D;  // in WorldMap::object_kinds: base:model_cow_spotted, the one in the guide's example

struct Race {
    World world;
    const WorldMap& map;
    RiderId ann;
    std::vector<RideEvent> events;  // of all steps

    Race(const Content& content, const WorldMap& world_map, int computer_riders = 0, float per_km = 0) : map(world_map) {
        world.content = content;
        world.rules.computer_riders.count = computer_riders;
        world.rules.vehicles_per_km = per_km;
        world.rules.people_per_km = per_km;
        expect(startRace(world, baseId(TRACK_BAYSIDE)), "a race");
        ann = addRider(world, "Ann", content.bikes[0].id, RiderControl::PLAYER);
    }
    Rider& rider() { return *world.riders.find(ann); }
    void run(float seconds, const RiderInput& input = {}) {
        for (int i = 0; i < static_cast<int>(seconds * RATE); i++) {
            stepRace(world, map, std::vector<RiderInput>(world.riders.slotCount(), input), events);
            tidyWorld(world);
        }
    }
    // Beside or on the road, so many nodes behind the start. On the ground.
    Vec3f place(int node, float to_x = 0) {
        const Vec2f& pos = world.content.tracks.find(world.track)->path->nodes[static_cast<std::size_t>(node)].pos;
        const ObjectId probe = addObject(world, COW, {pos.x + to_x, pos.y, LOWEST_GROUND}, 0);
        world.objects.find(probe)->needs_ground = true;
        run(0.04f);
        const Vec3f found = world.objects.find(probe)->pos;
        removeObject(world, probe);
        return found;
    }
    bool has(RideEventKind kind) const { return std::ranges::any_of(events, [&](const RideEvent& event) { return event.kind == kind; }); }
};

// How high it gets in some seconds, over where it was.
template <typename Height>
float highestIn(Race& race, float seconds, const Height& height) {
    const float from = height();
    float highest = 0;
    for (float time = 0; time < seconds; time += 1.0f / RATE) {
        race.run(1.0f / RATE);
        highest = std::max(highest, height() - from);
    }
    return highest;
}

void testThrown(const Content& content, const WorldMap& map) {
    std::puts("Thrown up at 10 m a second:");
    Race race(content, map);
    race.run(6);
    const Vec3f place = race.place(12);

    setVelocity(race.world, race.rider(), {0, 0, 10});
    expect(race.rider().body.on_bike && velocityOf(race.rider()).z == 10, "a rider who stands there");
    const float bike = highestIn(race, 1.5f, [&] { return positionOf(race.rider()).z; });
    race.run(4);
    check(bike > 2 && bike < 8 && race.rider().body.on_bike && std::fabs(velocityOf(race.rider()).z) < 1, std::format("goes {:.1f} m up with the bike, and lands on the wheels", bike));
    setVelocity(race.world, race.rider(), {0, 0, 0});

    fallOff(race.rider());
    race.run(0.1f);
    expect(!race.rider().body.on_bike && race.has(RideEventKind::RIDER_THROWN_OFF), "rider.fall");
    setVelocity(race.world, race.rider(), {0, 0, 10});
    const float body = highestIn(race, 1.5f, [&] { return positionOf(race.rider()).z; });
    race.run(8);
    check(body > 2 && body < 8 && race.rider().body.on_bike, std::format("off it their body goes {:.1f} m up, and later they are put back", body));

    const VehicleId taxi = addFreeCar(race.world, 0, place, 0);
    race.run(2);
    setVelocity(race.world, *race.world.vehicles.find(taxi), {0, 0, 10});
    const float car = highestIn(race, 1.5f, [&] { return positionOf(*race.world.vehicles.find(taxi)).z; });
    race.run(3);
    check(car > 2 && car < 8 && RR_vec3Length(velocityOf(*race.world.vehicles.find(taxi))) < 0.5f, std::format("a car that rested goes {:.1f} m up, and rests again", car));

    const PersonId person = addPerson(race.world, {place.x + 8, place.y, place.z}, 0, FIRST_PERSON_SKIN);
    putOnGround(*race.world.people.find(person));
    race.run(1);
    setVelocity(race.world, *race.world.people.find(person), {0, 0, 10});
    const float from = positionOf(*race.world.people.find(person)).z;
    const float walker = highestIn(race, 1.2f, [&] { return positionOf(*race.world.people.find(person)).z; });
    race.run(4);
    const Person& down = *race.world.people.find(person);
    check(walker > 2 && walker < 8 && down.state == PersonState::DOWN && down.body.pos.z < from + 0.3f, std::format("somebody on foot goes {:.1f} m up, and lies there", walker));
    setPosition(race.world, *race.world.people.find(person), {place.x + 8, place.y, place.z + 20});
    race.run(4);
    expect(race.world.people.find(person)->body.pos.z < from + 0.3f, "who is put high up falls down");

    const ObjectId cow = addObject(race.world, COW, {place.x - 8, place.y, place.z}, 0);
    race.world.objects.find(cow)->is_loose = true;
    setVelocity(race.world, *race.world.objects.find(cow), {3, 0, 10});
    setSpin(race.world, *race.world.objects.find(cow), {2, 1, 0});
    const float thing = highestIn(race, 1.5f, [&] { return positionOf(*race.world.objects.find(cow)).z; });
    race.run(10);
    const MovingObject& lies = *race.world.objects.find(cow);
    check(thing > 2 && thing < 8 && RR_vec3Length(lies.vel) == 0 && std::fabs(lies.pos.z - place.z) < 3, std::format("a loose cow goes {:.1f} m up, and comes to rest", thing));
    expect(isWhole(race.world, map), "another PC would take this race");
}

void testPutElsewhere(const Content& content, const WorldMap& map) {
    std::puts("Put somewhere else:");
    Race race(content, map);
    race.run(6);
    Vec3f elsewhere = race.place(30);
    const float before = trackPosOf(race.world, race.rider()).dist;
    elsewhere.z += 1;
    setPosition(race.world, race.rider(), elsewhere);
    expect(RR_vec3Distance(positionOf(race.rider()), elsewhere) < 0.01f, "they are there at once");
    const Vec2f& next = race.world.content.tracks.find(race.world.track)->path->nodes[31].pos;
    setHeading(race.world, race.rider(), consoleAtan2(next.y - elsewhere.y, next.x - elsewhere.x));
    race.run(4);
    const float after = trackPosOf(race.world, race.rider()).dist;
    check(race.rider().body.on_bike && RR_vec3Distance(positionOf(race.rider()), elsewhere) < 5 && after > before + 100, std::format("a rider {:.0f} m further along the road stands there, and the race knows it", after - before));

    const VehicleId taxi = addFreeCar(race.world, 0, race.place(12), 0);
    race.run(1);
    const Vec3f there = race.place(40);
    setPosition(race.world, *race.world.vehicles.find(taxi), there);
    race.run(2);
    const Vehicle& car = *race.world.vehicles.find(taxi);
    check(RR_vec3Distance(car.body.pos, there) < 3 && std::abs(car.node - 40) < 4, std::format("a car stands there, at node {}", car.node));
    giveTask(race.world, *race.world.vehicles.find(taxi), CarTask::DRIVE);
    race.run(5);
    expect(RR_vec3Length(velocityOf(*race.world.vehicles.find(taxi))) > 5, "and drives on from there");
    expect(isWhole(race.world, map), "another PC would take this race");
}

void testHits(const Content& content, const WorldMap& map) {
    std::puts("In the way:");
    RiderInput input;
    for (const bool is_loose : {false, true}) {
        Race race(content, map);
        race.run(6);
        const Vec3f from = race.place(12), to = race.place(13);
        const float heading = consoleAtan2(to.y - from.y, to.x - from.x);
        const Vec3f ahead = {consoleCos(heading), consoleSin(heading), 0};
        const Vec3f cow_place = RR_vec3Add(from, RR_vec3Scale(ahead, 15));
        const ObjectId cow = addObject(race.world, COW, cow_place, heading + PI / 2);
        race.world.objects.find(cow)->is_loose = is_loose;
        ObjectHits hits;
        const auto ride = [&](float seconds) {
            int count = 0;
            for (int i = 0; i < static_cast<int>(seconds * RATE); i++) {
                race.events.clear();
                race.run(1.0f / RATE);
                for (const ObjectHit& hit : hits.step(race.world, race.events)) {
                    count += hit.object == cow ? 1 : 0;
                }
            }
            return count;
        };
        setPosition(race.world, race.rider(), {from.x, from.y, from.z + 0.9f});
        setHeading(race.world, race.rider(), heading);
        setVelocity(race.world, race.rider(), RR_vec3Scale(ahead, 20));
        const int by_rider = ride(3);
        const float gone = RR_vec3Distance(race.world.objects.find(cow)->pos, cow_place);
        const float ridden = RR_vec3Dot(RR_vec3Sub(positionOf(race.rider()), from), ahead);
        check(by_rider >= 1 && (is_loose ? gone > 1 : gone == 0 && ridden < 16), std::format("a rider into a {} cow: {} hits, it is {:.1f} m away and they got {:.1f} m", is_loose ? "loose" : "solid", by_rider, gone, ridden));

        setPosition(race.world, race.rider(), race.place(20));
        setPosition(race.world, *race.world.objects.find(cow), cow_place);
        const VehicleId taxi = addFreeCar(race.world, 0, from, heading);
        ride(1);
        setVelocity(race.world, *race.world.vehicles.find(taxi), RR_vec3Scale(ahead, 20));
        const int by_car = ride(3);
        const float driven = RR_vec3Dot(RR_vec3Sub(positionOf(*race.world.vehicles.find(taxi)), from), ahead);
        const float away = RR_vec3Distance(race.world.objects.find(cow)->pos, cow_place);
        check(by_car >= 1 && (is_loose ? away > 1 : away == 0 && driven < 15), std::format("a car: {} hits, it is {:.1f} m away and the car got {:.1f} m", by_car, away, driven));
        expect(isWhole(race.world, map), "another PC would take this race");

        if (!is_loose) {  // the other way round: the cow comes to a car that rests
            const Vec3f stands = race.place(24);
            setPosition(race.world, *race.world.vehicles.find(taxi), stands);
            race.world.vehicles.find(taxi)->orders.has_controls = true;
            race.world.vehicles.find(taxi)->orders.controls.brake = 1;
            ride(4);
            const Vec3f rests = positionOf(*race.world.vehicles.find(taxi));
            setPosition(race.world, *race.world.objects.find(cow), {stands.x - 10, stands.y, stands.z});
            setVelocity(race.world, *race.world.objects.find(cow), {5, 0, 0});
            ride(3);
            const float pushed = RR_vec3Distance(positionOf(*race.world.vehicles.find(taxi)), rests);
            check(pushed > 1, std::format("a cow that walks into a car that rests pushes it {:.1f} m", pushed));
        }
    }
}

void testTaken(const Content& content, const WorldMap& map) {
    std::puts("Taken from the roadside:");
    const std::vector<StandingThing>& standing = content.things->standing;
    // One that is large enough to be driven into, and stands alone.
    const auto thing = std::ranges::find_if(standing, [&](const StandingThing& each) {
        const ObjectKind& kind = map.object_kinds[static_cast<std::size_t>(each.kind)];
        const auto is_near = [&](const StandingThing& other) { return &other != &each && RR_vec3Distance(other.position, each.position) < 15; };
        return kind.is_box && kind.width_cm > 150 && kind.depth_cm > 150 && kind.height_cm > 150 && kind.width_cm < 600 && std::ranges::none_of(standing, is_near);
    });
    if (thing == standing.end()) {
        expect(false, "there is one");
        return;
    }
    const auto number = static_cast<std::uint32_t>(thing - standing.begin());
    std::printf("      %s\n", thing->model.text().c_str());
    Race race(content, map);
    race.run(1);
    const auto isInTheWay = [&] {  // a body that is thrown at it
        const PersonId person = addPerson(race.world, RR_vec3Add(thing->position, {-6, 0, 1.5f}), 0, FIRST_PERSON_SKIN);
        setVelocity(race.world, *race.world.people.find(person), {30, 0, 0});
        race.run(0.4f);
        const float x = positionOf(*race.world.people.find(person)).x;
        removePerson(race.world, person);
        return x < thing->position.x;
    };
    expect(isInTheWay(), "it stands there");
    const ObjectId id = takeThing(race.world, number);
    const MovingObject& object = *race.world.objects.find(id);
    expect(object.kind == thing->kind && RR_vec3Distance(object.pos, thing->position) == 0 && !takeThing(race.world, number), "it can be taken once");
    expect(isInTheWay(), "and stands there still, as an object");
    setPosition(race.world, *race.world.objects.find(id), RR_vec3Add(thing->position, {0, 0, 50}));
    expect(!isInTheWay(), "but no more once that is elsewhere");
    expect(isWhole(race.world, map), "another PC would take this race");
    expect(putThingBack(race.world, id) && race.world.taken_things.empty() && race.world.objects.size() == 0 && isInTheWay(), "until it is put back");
}

// The largest numbers that scripts can give, and any others.
void testAnyNumbers(const Content& content, const WorldMap& map) {
    std::puts("Any numbers:");
    Race race(content, map, 6, 20);
    Random random(g_seed + 1);
    const auto any = [&](float most) {
        const int kind = RR_randI(random, 5);
        return kind == 0 ? most : kind == 1 ? -most : kind == 2 ? 0 : (RR_randF(random, 2) - 1) * (kind == 3 ? most : most * 0.02f);
    };
    const auto move = [&](auto& thing) {
        const Vec3f& pos = positionOf(thing);
        switch (RR_randI(random, 5)) {
            case 0: setPosition(race.world, thing, {any(FARTHEST_PLACE), any(FARTHEST_PLACE), any(HIGHEST_PLACE)}); break;
            case 1: setPosition(race.world, thing, {std::clamp(pos.x + any(30), -FARTHEST_PLACE, FARTHEST_PLACE), std::clamp(pos.y + any(30), -FARTHEST_PLACE, FARTHEST_PLACE), std::clamp(pos.z + any(30), -HIGHEST_PLACE, HIGHEST_PLACE)}); break;
            case 2: setVelocity(race.world, thing, {any(FASTEST_MOTION), any(FASTEST_MOTION), any(FASTEST_MOTION)}); break;
            case 3: setHeading(race.world, thing, any(60)); break;
            default: setSpin(race.world, thing, {any(12.5f), any(12.5f), any(12.5f)}); break;
        }
    };
    const int kinds = static_cast<int>(map.object_kinds.size());
    int steps = 0;
    bool is_whole = true;
    for (; steps < 200 * RATE && is_whole; steps++) {
        if (steps % 50 == 0 && race.world.objects.size() < 60) {
            const ObjectId id = addObject(race.world, RR_randI(random, kinds), RR_vec3Add(positionOf(race.rider()), {any(20), any(20), any(5)}), any(6));
            MovingObject& object = *race.world.objects.find(id);
            object.is_loose = RR_randI(random, 3) > 0;
            object.scale = RR_randI(random, 4) == 0 ? 100 : RR_randI(random, 4) == 0 ? 0.01f : 1;
            takeThing(race.world, static_cast<std::uint32_t>(RR_randI(random, static_cast<int>(content.things->standing.size()))));
        }
        for (auto [id, rider] : race.world.riders) {
            RR_randI(random, 20) == 0 ? move(rider) : void();
            RR_randI(random, 200) == 0 ? fallOff(rider) : void();
        }
        for (auto [id, car] : race.world.vehicles) {
            RR_randI(random, 30) == 0 ? move(car) : void();
        }
        for (auto [id, person] : race.world.people) {
            RR_randI(random, 30) == 0 ? move(person) : void();
        }
        for (auto [id, object] : race.world.objects) {
            RR_randI(random, 30) == 0 ? move(object) : void();
        }
        race.events.clear();
        race.run(1.0f / RATE);
        is_whole = isWhole(race.world, map);
        for (const auto [id, rider] : race.world.riders) {
            const Vec3f& pos = positionOf(rider);
            is_whole = is_whole && std::isfinite(pos.x + pos.y + pos.z) && std::isfinite(RR_vec3Length(velocityOf(rider))) && std::isfinite(rider.machine.body.pos.x);
        }
    }
    check(is_whole, std::format("after {} steps every PC would still take the race", steps));
}

// --- A mod ---

// Each function once, and what is wrong is an error in Lua.
const std::string EACH_ONCE = R"(
    local function near(a, b) return math.abs(a - b) < 0.01 end
    local function fails(text, call, ...)
        local is_fine, message = pcall(call, ...)
        assert(not is_fine and message:find(text, 1, true), tostring(message))
    end
    events.onRaceStart(function()
        local rider = race.riders()[1]
        local x, y, z = rider.position()
        local taxi = race.addVehicle({ model = "base:model_car_taxi", x = x + 12, y = y, z = z })
        local person = race.addPerson({ x = x + 6, y = y + 6, z = z, stays = true })
        local object = race.addObject({ model = MODEL, x = x, y = y + 9, z = z + 3, heading = 90, scale = 2, solid = false })
        for _, who in ipairs({ rider, taxi, person, object }) do
            who.setPosition(x + 1, y + 2, z + 3)
            local px, py, pz = who.position()
            assert(near(px, x + 1) and near(py, y + 2) and near(pz, z + 3))
            who.setHeading(-90)
            assert(near(who.heading(), 270))
            who.setVelocity(1, 2, 3)
            local vx, vy, vz = who.velocity()
            assert(near(vx, 1) and near(vy, 2) and near(vz, 3))
            who.setSpin(10, 20, 30)
            local wx, wy, wz = who.spin()
            assert(near(wx, 10) and near(wy, 20) and near(wz, 30))
            fails("from -300 to 300", who.setVelocity, 0, 0, 301)
            fails("needs three numbers", who.setVelocity, 0 / 0, 0, 0)
            fails("from -720 to 720", who.setSpin, 1000, 0, 0)
            fails("from -4000 to 4000", who.setPosition, 0, 0, 5000)
            fails("setPosition", who.setPosition, 1, 2)
            fails("setHeading", who.setHeading, "north")
        end
        assert(taxi.isFree() and rider.isOnBike())
        rider.fall()
        assert(object.model() == MODEL and near(object.scale(), 2) and not object.isSolid() and not object.isLoose())
        object.setSolid(true) object.setLoose(true) object.setScale(0.5)
        assert(near(object.scale(), 0.5) and object.isSolid() and object.isLoose())
        object.setAnimation("my_mod:walk") object.setAnimation(nil)
        fails("setScale", object.setScale, 0)
        assert(object.putBack() == false and object.isInRace())
        assert(race.objects()[1] == object and race.objectsNear(rider, 50)[1] == object and #race.objectsNear(object, 50) == 0)
        sound.play("base:sound_cow_1", { object = object, loop = true })
        effects.play("base:effect_sparks", { object = object, position = { z = 1 } })
        fails("needs an object", sound.play, "base:sound_cow_1", { object = rider })
        race.removeObject(object)
        assert(not object.isInRace() and #race.objects() == 0)
        fails("no longer in the race", object.position)
        fails("there is no model", race.addObject, { model = "my_mod:nothing", x = 0, y = 0 })
        fails("needs an object", race.removeObject, rider)
        race.addZone({ name = "my_mod:here", x = x, y = y, z = z, radius = 5, height = 5 })
        fails("radius", race.addZone, { name = "my_mod:here", x = x, y = y, z = z, radius = -5, height = 5 })
        assert(race.removeZone("my_mod:here") and not race.removeZone("my_mod:here"))
        for _, thing in ipairs(race.thingsNear(rider, 500)) do
            local taken = race.takeThing(thing)
            if taken then
                assert(taken.model() == thing.model and near(taken.position(), thing.x) and race.takeThing(thing) == nil)
                for _, other in ipairs(race.things(thing.model)) do assert(other.number ~= thing.number) end
                assert(taken.putBack() and not taken.isInRace())
                shared.is_done = true
                break
            end
        end
    end)
)";

void testEachOnce(const Content& content, const WorldMap& map) {
    Race race(content, map);
    Mod mod = testMod("my_mod", 1, "");
    mod.files["main.lua"] = "local MODEL = '" + map.object_kinds[COW].model.text() + "'\n" + EACH_ONCE;
    std::string wrong;
    const int listener = addLogListener([&wrong](const LogRecord& record) { wrong += record.category == "lua" ? record.message : ""; });
    const std::unique_ptr<RaceScripts> scripts = makeLuaScripts();
    std::string problem;
    check(scripts->load({testMod("base", 1, ""), mod}, race.world, problem), "it loads " + problem);
    ScriptSteps steps;
    steps.raceBegins();
    race.run(1.0f / RATE);
    steps.run(*scripts, race.world, {}, race.events);
    check(wrong.empty() && race.world.shared_values.contains(*TextId::parse("my_mod:is_done")), "each function does what the guide says " + wrong);
    removeLogListener(listener);
    race.run(3);
    expect(!race.rider().body.on_bike && isWhole(race.world, map), "and the race goes on");
}

// Both only by the functions for places and speeds: cows that cross the road before whoever rides into the zone, and a whirl of the
// mod's own that takes along what is near.
const std::string WHIRL_AND_COWS = R"(
    local cows, middle, turning = {}, nil, {}
    local function count(name) shared[name] = (shared[name] or 0) + 1 end
    events.onRaceStart(function()
        cows, turning = {}, {}
        local x, y, z = race.riders()[1].position()
        middle = { x = x, y = y, z = z }
        race.addZone({ name = "my_mod:crossing", x = x, y = y, z = z - 20, radius = 60, height = 60 })
        race.addVehicle({ model = "base:model_car_taxi", x = x + 12, y = y, z = z })
        race.addPerson({ x = x + 6, y = y + 6, z = z, stays = true })
        for i = 1, 6 do race.addObject({ model = MODEL, x = x + 5 + i, y = y - 8, loose = i % 2 == 0, heading = i * 50 }) end
    end)
    events.onZoneEnter(function(event)
        assert(event.rider and not event.vehicle)
        count("riders_in")
        local x, y = event.rider.position()
        local cow = race.addObject({ model = MODEL, x = x + 20, y = y + 10, heading = 180 })
        cow.setVelocity(-2, 0, 0)
        cows[#cows + 1] = { object = cow, ends = race.time() + 8 }
    end)
    events.onZoneEnter(function(event)
        if event.vehicle then count("vehicles_in") end
        if event.person then count("people_in") end
        if event.object then count("objects_in") end
    end, { all = true })
    events.onObjectHit(function(event) assert(event.object.isInRace() and event.strength > 0) count("hits") end)
    local function whirl(who)
        local x, y, z = who.position()
        local dx, dy = x - middle.x, y - middle.y
        local away = math.max(math.sqrt(dx * dx + dy * dy), 0.1)
        local inward = (away - 10) * 0.8
        who.setVelocity((-dy * 9 - dx * inward) / away, (dx * 9 - dy * inward) / away, math.max(math.min((middle.z + 8 - z) * 1.5, 6), -6))
    end
    events.onStep(function()
        for i = #cows, 1, -1 do
            if race.time() > cows[i].ends then race.removeObject(table.remove(cows, i).object) end
        end
        local time = race.step() % 750
        if time < 250 or time > 450 then return end
        for _, rider in ipairs(race.riders()) do
            local x, y, z = rider.position()
            if (x - middle.x) ^ 2 + (y - middle.y) ^ 2 < 900 then whirl(rider) shared.highest_rider = math.max(shared.highest_rider or -1000, z - middle.z) end
        end
        for _, vehicle in ipairs(race.vehiclesNear(middle, 30)) do whirl(vehicle) shared.highest_car = math.max(shared.highest_car or -1000, select(3, vehicle.position()) - middle.z) end
        for _, person in ipairs(race.peopleNear(middle, 30)) do whirl(person) end
        for _, object in ipairs(race.objectsNear(middle, 30)) do whirl(object) object.setSpin(0, 0, 200) shared.highest_object = math.max(shared.highest_object or -1000, select(3, object.position()) - middle.z) end
        if time == 300 then
            for _, thing in ipairs(race.thingsNear(middle, 300)) do
                local object = race.takeThing(thing)
                if object then count("taken") object.setPosition(middle.x, middle.y + 10, middle.z + 3) break end
            end
        end
    end)
)";

void testOnline(const Content& content, const WorldMap& map) {
    std::puts("A mod with cows and a whirl, online:");
    std::vector<std::string> logged;
    const int listener = addLogListener([&logged](const LogRecord& record) {
        if (record.category == "lua") {
            logged.emplace_back(record.message);
        }
    });
    Mod mod = testMod("my_mod", 1, "");
    mod.files["main.lua"] = "local MODEL = '" + map.object_kinds[COW].model.text() + "'\n" + WHIRL_AND_COWS;
    HostSettings settings = raceSettings(4, baseId(TRACK_BAYSIDE));
    settings.content = content;
    settings.map = &map;
    settings.race.rules.vehicles_per_km = 9;
    settings.race.rules.people_per_km = 9;
    settings.mods = {testMod("base", 1, ""), mod};
    for (Mod& each : settings.mods) {
        each = unpackMod(packMod(each)).value();
    }
    settings.make_scripts = makeLuaScripts;
    const std::vector<Mod> mods = settings.mods;
    Session session(settings, FAR_NETWORK);
    const auto join = [&](const std::string& name) {
        JoinSettings how;
        how.names = {name};
        how.bike = content.bikes[0].id;
        how.mods = mods;
        how.make_scripts = makeLuaScripts;
        session.join(std::move(how));
        session.idle(3);
    };
    const auto ride = [&](double seconds) {
        session.run(seconds, [&](TestClient& test_client, std::size_t player) {
            const Rider* const own = test_client.rider(player);
            return own != nullptr && own->is_active && own->machine.racer.index % 2 == 1 ? roadInput(test_client.client->world(), *own, 0) : RiderInput{};
        });
    };
    join("Ann");
    join("Bob");
    ride(12);
    const std::size_t objects = session.host().world().objects.size();
    join("Cy");  // in the middle of it
    ride(35);
    session.checkAgreement();
    removeLogListener(listener);
    const World& world = session.host().world();
    const auto number = [&](const char* name) {
        const auto found = world.shared_values.find(*TextId::parse(std::format("my_mod:{}", name)));
        const double* const value = found != world.shared_values.end() ? std::get_if<double>(&found->second) : nullptr;
        return value != nullptr ? *value : 0;
    };
    check(logged.empty(), "no errors in the script " + (logged.empty() ? "" : logged[0]));
    check(objects >= 6 && number("riders_in") >= 5, std::format("{} riders came into the zone, and {} objects are there", number("riders_in"), objects));
    check(number("vehicles_in") >= 1 && number("people_in") >= 1 && number("objects_in") >= 6, std::format("whoever asks hears of {} vehicles, {} people and {} objects in it", number("vehicles_in"), number("people_in"), number("objects_in")));
    check(number("highest_rider") > 4 && number("highest_car") > 4 && number("highest_object") > 4,
          std::format("the whirl lifts riders {:.1f} m, cars {:.1f} m and objects {:.1f} m", number("highest_rider"), number("highest_car"), number("highest_object")));
    check(number("taken") >= 1, std::format("{} things are taken from the roadside, {} hits", number("taken"), number("hits")));
    check(isWhole(world, map), "every PC would take this race");
}

}  // namespace

int main(int argument_count, char** arguments) {
    startTests(argument_count, arguments);
    if (std::string(TEST_ROM).empty()) {
        std::puts("skipped: no ROM");
        return finishTest("moving_things_test");
    }
    const std::optional<Assets> assets = loadAssets(readWholeFile(TEST_ROM));
    expect(assets.has_value(), "the ROM gives its assets");
    if (assets) {
        const Content content = raceContent(*assets);
        expect(assets->world.object_kinds[COW].model == baseId(MODEL_COW_SPOTTED), "the cow has the name that the guide says");
        testThrown(content, assets->world);
        testPutElsewhere(content, assets->world);
        testHits(content, assets->world);
        testTaken(content, assets->world);
        testAnyNumbers(content, assets->world);
        testEachOnce(content, assets->world);
        testOnline(content, assets->world);
    }
    return finishTest("moving_things_test");
}
