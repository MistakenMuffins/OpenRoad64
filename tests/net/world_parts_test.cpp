// A World that is taken apart and put together again must ride on as the first one, to the last bit; and no part from
// outside may do harm.
#include "net/world_parts.hpp"

#include <algorithm>
#include <climits>
#include <cstdio>
#include <format>

#include "../assets/read_file.hpp"
#include "../check_test.hpp"
#include "../game/made_up_world.hpp"
#include "../road_input.hpp"
#include "assets/asset_names.hpp"
#include "game/people/spawn.hpp"
#include "game/race/patrol.hpp"
#include "game/race/police.hpp"
#include "game/race/race_content.hpp"
#include "game/race/race_step.hpp"
#include "game/riders/orders.hpp"
#include "game/traffic/spawn.hpp"
#include "game/traffic/traffic.hpp"

namespace {

void check(bool is_right, const std::string& what) { expect(is_right, what.c_str()); }

World newRace(const Content& content, const TextId& track, int riders, int steps_per_second = RaceRules{}.steps_per_second) {
    World world;
    world.content = content;
    world.rules.has_own_randoms = true;
    world.rules.steps_per_second = steps_per_second;
    world.rules.vehicles_per_km = 9;
    world.rules.people_per_km = 30;
    // Riders wear something too.
    for (const char* kind : {"test:hat", "test:plate", "test:bat"}) {
        world.content.attachments.kinds.add(*TextId::parse(kind), {.model = baseId(MODEL_WEAPON_BASEBALL_BAT), .place = "head"});
    }
    world.content.rider_voices.add(*TextId::parse("test:clown"), {.light = *TextId::parse("test:cries"), .hard = {}, .knocked_out = {}});
    world.content.rider_models.add(*TextId::parse("test:clown"), {.sport = *TextId::parse("test:model_clown"), .cruiser = {}});
    expect(startRace(world, track), "a race");
    for (int i = 0; i < riders; i++) {
        const std::uint32_t bike = static_cast<std::uint32_t>(i) % static_cast<std::uint32_t>(content.bikes.size());
        addRider(world, "Rider " + std::to_string(i), content.bikes[bike].id, i % 4 == 0 ? RiderControl::PLAYER : RiderControl::COMPUTER);
    }
    for (auto [id, rider] : world.riders) {
        rider.voice = id.index % 3 == 1 ? world.content.rider_voices[0].id : TextId();
        rider.model = id.index % 3 == 0 ? world.content.rider_models[0].id : TextId();
        for (std::uint32_t i = 0; i < id.index % 4; i++) {
            attach(rider, world.content.attachments.kinds[i].id);
        }
    }
    return world;
}

// The players ride wildly, so that there is something of everything.
std::vector<RiderInput> wildInputs(const World& world, Random& random) {
    std::vector<RiderInput> inputs(world.riders.slotCount());
    for (const auto [id, rider] : world.riders) {
        inputs[id.index] = roadInput(world, rider, RR_randF(random, 12) - 6);
        if (RR_rand01(random) < 0.02f) {
            inputs[id.index].buttons = RideButtons::fromBits(static_cast<std::uint8_t>(RR_randI(random, 256)));
        }
    }
    return inputs;
}

// Into a World that knows nothing but the content.
World rebuilt(const World& world, const WorldMap& map) {
    World copy;
    copy.content = world.content;
    bool is_right = true;
    for (const auto& [key, part] : partsOf(world)) {
        const std::optional<Bytes> sent = applyChange({}, packChange({}, part));
        is_right = is_right && sent && *sent == part && setPart(copy, key, *sent);
    }
    expect(is_right && isWhole(copy, map), "every part of a race is taken back");
    return copy;
}

void testRidesOn(const Content& content, const WorldMap& map, const TextId& track, int seconds, int rate = 25) {
    World world = newRace(content, track, 14, rate);
    world.shared_values[SPORT_BIKE] = std::string("a text");
    world.shared_values[CRUISER] = 1.5;
    world.signals.setAll(LightKind::RED, true);
    world.signals.setAt(300, lightBit(LightKind::ARROW), true);
    stopCue(world.cues, addCue(world.cues, {.what = *TextId::parse("mod:sound_a"), .place = {1, 2, 3}, .lasts = true}, 5), 6);
    addCue(world.cues, {.kind = CueKind::EFFECT, .what = *TextId::parse("mod:effect_b"), .has_place = true, .volume = 0.5f}, 7);
    world.cues.song = *TextId::parse("mod:song_c");
    // Orders that change nothing in how they ride yet, but all have to arrive.
    for (auto [id, rider] : world.riders) {
        rider.orders.target = {.kind = AimKind::PLACE, .place = {1, 2, 3}};
        rider.orders.distance = 12.5f;
        rider.orders.steer = -90;
        rider.orders.throttle = 200;
        rider.orders.buttons = {RideButton::KICK};
        rider.orders.press_until = {1, 2, 0, 0, 0, 0, 1};
    }
    Random random;
    WorldParts told = partsOf(world);
    std::vector<RideEvent> events;
    World copy = rebuilt(world, map);
    std::size_t changed_bytes = 0, part_bytes = 0;
    int crashes = 0, put_back = 0, flying = 0, differences = 0, people_hit = 0;
    for (int i = 0; i < seconds * rate; i++) {
        if (i % (10 * rate) == 0) {
            copy = rebuilt(world, map);
        }
        const std::vector<RiderInput> inputs = wildInputs(world, random);
        events.clear();
        stepRace(world, map, inputs, events);
        std::vector<RideEvent> same_events;
        stepRace(copy, map, inputs, same_events);
        crashes += static_cast<int>(std::ranges::count(events, RideEventKind::CRASH, &RideEvent::kind));
        put_back += static_cast<int>(std::ranges::count(events, RideEventKind::PUT_BACK, &RideEvent::kind));
        people_hit += static_cast<int>(std::ranges::count(events, RideEventKind::PERSON_RUN_OVER, &RideEvent::kind));
        for (const auto [id, rider] : world.riders) {
            flying += rider.machine.state == BikeState::AIRBORNE;
        }
        const WorldParts now = partsOf(world);
        differences += now != partsOf(copy) || events.size() != same_events.size();
        for (const auto& [key, part] : now) {
            const Bytes change = packChange(told[key], part);
            const std::optional<Bytes> again = applyChange(told[key], change);
            differences += !again || *again != part;
            changed_bytes += change.size();
            part_bytes += part.size();
        }
        told = now;
    }
    check(differences == 0, std::format("{} at {} steps: put together again, it rides on in the same way", track.text(), rate));
    std::printf("      %d crashes, %d put back, %d steps in the air, best %.0f m; a step changes %zu of %zu bytes\n", crashes, put_back,
                flying, static_cast<double>(world.race.order[0].dist), changed_bytes / static_cast<std::size_t>(seconds * rate),
                part_bytes / static_cast<std::size_t>(seconds * rate));
    check(crashes > 0 && put_back > 0 && flying > 0 && people_hit > 0, std::format("with crashes, riders put back, jumps, and {} of {} people run over", people_hit, world.race.people_spawned));
}

void testPacking() {
    Random random;
    const auto someBytes = [&](int longest) {
        Bytes bytes(static_cast<std::size_t>(RR_randI(random, longest)));
        for (std::uint8_t& byte : bytes) {
            byte = RR_randI(random, 3) == 0 ? static_cast<std::uint8_t>(RR_randI(random, 256)) : std::uint8_t{0};
        }
        return bytes;
    };
    bool is_right = true;
    for (int i = 0; i < 20000; i++) {
        const Bytes before = someBytes(40), after = someBytes(40);
        is_right = is_right && applyChange(before, packChange(before, after)) == after;
        const std::optional<Bytes> nonsense = applyChange(before, before);
        is_right = is_right && (!nonsense || nonsense->size() <= MAX_PART);
    }
    expect(is_right, "a change turns one part into the other, and nonsense does no harm");
}

void testAttachments(const Content& content, const WorldMap& map, const TextId& track) {
    const World world = newRace(content, track, 8);
    const auto isTaken = [&](std::vector<TextId> attachments) {
        World changed = world;
        (*changed.riders.begin()).value.attachments = std::move(attachments);
        World copy;
        copy.content = world.content;
        bool is_ok = true;
        for (const auto& [key, part] : partsOf(changed)) {
            is_ok = is_ok && setPart(copy, key, part);
        }
        return is_ok && isWhole(copy, map);
    };
    const TextId hat = *TextId::parse("test:hat"), plate = *TextId::parse("test:plate");
    expect(isTaken({}) && isTaken({hat, plate}), "what riders wear is sent along");
    expect(!isTaken({hat, *TextId::parse("test:wig")}) && !isTaken({TextId()}) && !isTaken({hat, plate, hat}), "but not unknown things, nor one of them twice");
    World many = world;
    std::vector<TextId> all;
    for (std::size_t i = 0; i <= MAX_ATTACHMENTS; i++) {
        all.push_back(*TextId::parse("test:thing_" + std::to_string(i)));
        many.content.attachments.kinds.add(all.back(), {});
    }
    Rider& first = (*many.riders.begin()).value;
    first.attachments = all;
    expect(!isWhole(many, map), "nor more than fit");
    first.attachments.pop_back();
    expect(isWhole(many, map), "as many as fit are fine");

    const std::uint32_t checksum = checksumOf(world.content);
    const auto isNoticed = [&](const auto& change) {
        Content changed = world.content;
        change(changed.attachments);
        return checksumOf(changed) != checksum;
    };
    expect(isNoticed([](Attachments& a) { a.kinds.add(*TextId::parse("test:late"), {}); }) && isNoticed([&](Attachments& a) { a.kinds.find(hat)->position.z = 0.1f; }) &&
               isNoticed([&](Attachments& a) { a.kinds.find(hat)->place = "face"; }) && isNoticed([](Attachments& a) { a.places.push_back({baseId(MODEL_BIKE_DUMOTO_500), "plate", "seat", {}, {}}); }),
           "another kind or place makes another content");
}

// What a host that means harm could send: every value that is accepted has to be harmless in the next steps.
void testDamagedParts(const Content& content, const WorldMap& map, const TextId& track) {
    World world = newRace(content, track, 8);
    Random random;
    std::vector<RideEvent> events;
    for (int i = 0; i < 20 * 25; i++) {
        if (i == 15 * 25) {
            // So that what is wrong in their orders is used in the next steps.
            int task = 0;
            for (auto [id, rider] : world.riders) {
                Aim aim;
                aim.kind = AimKind::RIDER;
                aim.rider = world.race.order[world.race.order[0].rider == id ? 1 : 0].rider;
                task++;
                giveTask(world, rider, static_cast<RideTask>(task % RIDE_TASK_COUNT), aim, 30, task % 2 == 0);
            }
        }
        stepRace(world, map, wildInputs(world, random), events);
    }
    // With somebody to go for, so that those numbers are used too.
    const PersonId person = addPerson(world, world.riders.find(world.race.order[0].rider)->machine.body.pos, 1, FIRST_PERSON_SKIN);
    for (auto [id, rider] : world.riders) {
        const Aim targets[] = {{.kind = AimKind::RIDER, .rider = world.race.order[0].rider}, {.kind = AimKind::PERSON, .person = person},
                               {.kind = AimKind::VEHICLE, .vehicle = world.race.traffic.empty() ? VehicleId() : world.race.traffic[0]}, {.kind = AimKind::PLACE, .place = rider.machine.body.pos}};
        rider.orders.has_target = true;
        rider.orders.target = targets[id.index % 4];
    }
    // Police who patrol, wait and chase, one who is about to come, and a police car after somebody.
    constexpr int POLICE_CAR = 29;
    const auto placeOfRider = [&](std::size_t place) { return world.race.order[place]; };
    int called = 0;
    for (const PoliceDuty duty : {PoliceDuty::PATROL, PoliceDuty::WAITING, PoliceDuty::PATROL}) {
        called += callPolice(world, {.dist = placeOfRider(0).dist + 150 + 60 * static_cast<float>(called), .duty = duty, .speed = 15, .is_backward = called == 0}) ? 1 : 0;
    }
    for (int i = 0; i < 5 * 25; i++) {
        stepRace(world, map, wildInputs(world, random), events);
    }
    int chasing = 0;
    for (auto [id, rider] : world.riders) {
        chasing += isComputersPolice(rider) && chasing == 0 && startChase(world, rider, placeOfRider(1).rider) ? 1 : 0;
    }
    called += callPolice(world, {.dist = placeOfRider(0).dist + 200, .duty = PoliceDuty::PATROL}) ? 1 : 0;
    if (world.content.vehicles.size() > POLICE_CAR) {
        Vehicle* const car = world.vehicles.find(addVehicle(world, *world.content.tracks.find(track)->path, POLICE_CAR, placeOfRider(0).dist + 40, 1));
        chasing += car != nullptr && startChase(world, *car, placeOfRider(0).rider) ? 1 : 0;
    }
    std::printf("      %d of the police called, %d chase\n", called, chasing);
    const WorldParts parts = partsOf(world);
    constexpr std::uint32_t ODD[] = {0, 1, 0x7FFFFFFF, 0x80000000, 0xFFFFFFFF, 0x7F7FFFFF, 0xFF7FFFFF, 0x7F800000, 0x7FC00000, 0x4B000000, 0xCB000000, 0x3F800000, 0x461C4000};
    int taken = 0, refused = 0;
    for (int i = 0; i < 6000; i++) {
        World damaged = world;
        bool is_ok = true;
        for (const auto& [key, part] : parts) {
            if (RR_randI(random, 4) != 0) {
                continue;
            }
            Bytes changed = part;
            const std::uint32_t number = RR_randI(random, 2) == 0 ? ODD[RR_randI(random, static_cast<int>(std::size(ODD)))] : RR_randNext(random);
            const auto at = static_cast<std::size_t>(RR_randI(random, static_cast<int>(changed.size())));
            const std::size_t count = RR_randI(random, 2) == 0 ? 1 : 4;
            for (std::size_t j = 0; j < count && at + j < changed.size(); j++) {
                changed[at + j] = static_cast<std::uint8_t>(number >> (8 * j));
            }
            is_ok = is_ok && setPart(damaged, key, changed);
        }
        if (!is_ok || !isWhole(damaged, map)) {
            refused++;
            continue;
        }
        taken++;
        for (int step = 0; step < 15 && damaged.is_running; step++) {  // as a client does
            events.clear();
            stepRace(damaged, map, wildInputs(damaged, random), events);
        }
        partsOf(damaged);
    }
    check(taken > 300 && refused > 300, std::format("of damaged races {} were ridden on without harm, {} refused", taken, refused));
}

// With a step backwards RR_eventRepeat would never come to an end.
void testPlansBackwards(const Content& content, const WorldMap& map, const TextId& track) {
    World world = newRace(content, track, 2);
    std::vector<RideEvent> events;
    stepRace(world, map, {}, events);
    bool is_refused = isWhole(world, map);
    for (SpawnPlan RaceState::* const plan : {&RaceState::pickup_plan, &RaceState::people_plan, &RaceState::vehicle_plan, &RaceState::police_plan}) {
        World damaged = world;
        damaged.race.*plan = {.step = -1, .next = 0};
        is_refused = is_refused && !isWhole(damaged, map);
    }
    expect(is_refused, "a race whose plans go backwards is refused");
}

// Numbers that would give the next vehicle or person no ID, and people that the original can't have.
void testPeople(const Content& content, const WorldMap& map, const TextId& track) {
    World world = newRace(content, track, 2);
    std::vector<RideEvent> events;
    stepRace(world, map, {}, events);
    const PersonId id = addPerson(world, world.riders.find(world.race.order[0].rider)->machine.body.pos, 1, FIRST_PERSON_SKIN);
    const auto isRefused = [&](const auto& change) {
        World damaged = world;
        change(damaged, *damaged.people.find(id));
        return !isWhole(damaged, map);
    };
    expect(isWhole(world, map) && isRefused([](World& w, Person&) { w.race.people_spawned = -1; }) && isRefused([](World& w, Person&) { w.race.people_spawned = INT_MAX; }) &&
               isRefused([](World& w, Person&) { w.race.vehicles_spawned = INT_MAX; }),
           "a race that has counted too many people or vehicles is refused");
    expect(!isRefused([](World&, Person& p) { p.skin = FIRST_POLICE_OUTFIT; }) && !isRefused([](World&, Person& p) { p.skin = FIRST_POLICE_OUTFIT + POLICE_OUTFIT_COUNT - 1; }), "somebody may wear the police's outfit");
    expect(isRefused([](World&, Person& p) { p.skin = FIRST_PERSON_SKIN - 1; }) && isRefused([](World&, Person& p) { p.skin = FIRST_PERSON_SKIN + PERSON_SKIN_COUNT; }) &&
               isRefused([](World&, Person& p) { p.number = -1; }) && isRefused([](World&, Person& p) { p.state = static_cast<PersonState>(0); }) &&
               isRefused([](World&, Person& p) { p.body.params.sphere_count = BodyParams::MAX_SPHERES + 1; }) &&
               isRefused([&](World&, Person& p) { p.obj[BodyEnd::HEAD].now.triangle.cell = static_cast<std::int32_t>(map.cells.size()); }),
           "and so is one with a person whose skin, number, state, body or ground there isn't");
}

}  // namespace

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    testPacking();
    testRidesOn(madeUpContent(), madeUpMap(), LONG_TRACK, 90);
    testRidesOn(madeUpContent(), madeUpMap(), LONG_TRACK, 60, 60);
    testDamagedParts(madeUpContent(), madeUpMap(), LONG_TRACK);
    testPlansBackwards(madeUpContent(), madeUpMap(), LONG_TRACK);
    testAttachments(madeUpContent(), madeUpMap(), LONG_TRACK);
    testPeople(madeUpContent(), madeUpMap(), LONG_TRACK);
    if (std::string(TEST_ROM).empty()) {
        std::puts("the rest skipped: no ROM");
        return finishTest("world_parts_test");
    }
    const std::optional<Assets> assets = loadAssets(readWholeFile(TEST_ROM));
    expect(assets.has_value(), "the ROM gives its assets");
    if (assets) {
        const Content content = raceContent(*assets);
        testRidesOn(content, assets->world, baseId(TRACK_BUMPS_N_JUMPS), 120);
        testRidesOn(content, assets->world, baseId(TRACK_BAYSIDE), 90, 17);
        testDamagedParts(content, assets->world, baseId(TRACK_BUMPS_N_JUMPS));
        testDamagedParts(content, assets->world, baseId(TRACK_FIGURE_EIGHT));  // round and round
    }
    return finishTest("world_parts_test");
}
