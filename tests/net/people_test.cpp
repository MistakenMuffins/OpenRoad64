// The people at the road: do they come, stay and leave as they should, what do a race's events say about them, and how does a
// ped hunt go? And online: does everybody have the same people, also who joins late and after the race began anew? Needs the
// ROM, for its roads.
#include "session.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <format>
#include <map>
#include <set>

#include "../assets/read_file.hpp"
#include "../road_input.hpp"
#include "assets/asset_names.hpp"
#include "assets/assets.hpp"
#include "game/people/spawn.hpp"
#include "game/race/race.hpp"
#include "game/race/race_content.hpp"
#include "game/race/race_step.hpp"
#include "game/race/racer_info.hpp"
#include "game/race/rules.hpp"
#include "game/riders/pick.hpp"
#include "net/world_parts.hpp"

namespace {

struct Setting {
    TextId track = baseId(TRACK_BAYSIDE);
    GameMode mode = GameMode::THRASH;
    float people_per_km = 3;
    float vehicles_per_km = 0;
    int players = 1;
    int computer_riders = 6;
    std::uint32_t seed = 1;
};

World newRace(const Content& content, const Setting& setting) {
    World world;
    world.content = content;
    world.random.seed = setting.seed;
    world.rules.mode = setting.mode;
    world.rules.people_per_km = setting.people_per_km;
    world.rules.vehicles_per_km = setting.vehicles_per_km;
    world.rules.computer_riders.count = setting.computer_riders;
    expect(startRace(world, setting.track), "a race");
    for (int i = 0; i < setting.players; i++) {
        addRider(world, std::format("Player {}", i), content.bikes[0].id, RiderControl::PLAYER);
    }
    addComputerRiders(world);
    return world;
}

// Players ride along the road; whoever is told to wait stands there.
std::vector<RiderInput> inputsOf(const World& world, bool do_players_wait = false) {
    std::vector<RiderInput> inputs(world.riders.slotCount());
    for (const auto [id, rider] : world.riders) {
        if (rider.control == RiderControl::PLAYER && !do_players_wait) {
            inputs[id.index] = roadInput(world, rider, static_cast<float>((world.step / 40 + id.index) % 3) * 3 - 3);
        }
    }
    return inputs;
}

float distOf(const World& world, const Person& person) {
    float nearest = 1e9f;
    for (const auto [id, rider] : world.riders) {
        nearest = std::min(nearest, RR_vec3Distance(rider.machine.body.pos, person.body.pos));
    }
    return nearest;
}

// --- Whoever is added by a call ---

void testAdded(const Content& content, const WorldMap& map) {
    World world = newRace(content, {.people_per_km = 0, .players = 2, .computer_riders = 0});
    const TrackPath& path = *content.tracks.find(world.track)->path;
    const auto placeAt = [&](float ahead, float beside) {
        const GridPlace start = gridPlace(path, 0);
        return Vec3f{start.place.x + std::cos(start.heading) * ahead - std::sin(start.heading) * beside, start.place.y + std::sin(start.heading) * ahead + std::cos(start.heading) * beside, 0};
    };
    expect(!addPerson(world, placeAt(5, 0), 0, FIRST_PERSON_SKIN - 1) && !addPerson(world, placeAt(5, 0), 0, FIRST_POLICE_OUTFIT - 1) && !addPerson(world, placeAt(5, 0), 0, FIRST_POLICE_OUTFIT + POLICE_OUTFIT_COUNT) && !addPerson(world, placeAt(5, 0), 0, FIRST_PERSON_SKIN + PERSON_SKIN_COUNT), "nobody has a skin that isn't a person's");
    std::vector<RideEvent> events;
    stepRace(world, map, inputsOf(world, true), events);  // now everybody stands on the road
    const float ground = (*world.riders.begin()).value.machine.body.pos.z;
    std::vector<PersonId> all;
    for (int i = 0; i < 60; i++) {  // more than ever come by themselves
        Vec3f place = placeAt(8 + static_cast<float>(i % 10) * 2, static_cast<float>(i / 10) * 1.5f - 4);
        place.z = ground;
        all.push_back(addPerson(world, place, static_cast<float>(i), FIRST_PERSON_SKIN + i % PERSON_SKIN_COUNT));
    }
    const std::set<std::uint32_t> generations = [&] {
        std::set<std::uint32_t> found;
        for (const PersonId id : all) {
            found.insert(id.generation);
        }
        return found;
    }();
    expect(world.people.size() == 60 && generations.size() == 60, "a call adds a person, as many as one likes");
    removePerson(world, all[3]);
    removePerson(world, all[3]);
    expect(world.people.size() == 59 && world.people.find(all[3]) == nullptr, "and another one takes them out again");
    int walked = 0;
    std::map<std::uint32_t, Vec3f> places;
    for (const auto [id, person] : world.people) {
        places[id.index] = person.body.pos;
    }
    for (int i = 0; i < 40 * 25; i++) {
        events.clear();
        stepRace(world, map, inputsOf(world), events);
    }
    int upright = 0;
    float nearest = 1e9f;
    for (const auto [id, person] : world.people) {
        walked += RR_vec3Distance(places[id.index], person.body.pos) > 0.5f ? 1 : 0;
        upright += person.isUpright() ? 1 : 0;
        nearest = std::min(nearest, distOf(world, person));
    }
    check(world.people.size() > 50 && nearest > 500 && upright > 30, std::format("{} are still there when the riders are {:.0f} m away, {} of them on their feet, {} moved", world.people.size(), nearest, upright, walked));
    expect(walked > 20, "and they walk about");
}

// Whoever is added while nobody has ridden a step yet is there when the race begins, with the ones that come by themselves.
void testAddedEarly(const Content& content, const WorldMap& map) {
    World world = newRace(content, {.people_per_km = 20});
    const TrackPath& path = *content.tracks.find(world.track)->path;
    const GridPlace start = gridPlace(path, 0);
    const PersonId early = addPerson(world, {start.place.x, start.place.y + 5, 500}, 0, FIRST_PERSON_SKIN);
    std::vector<RideEvent> events;
    std::set<int> numbers;
    bool is_there = true;
    for (int i = 0; i < 30 * 25; i++) {
        stepRace(world, map, inputsOf(world), events);
        is_there = is_there && world.people.find(early) != nullptr;
        for (const auto [id, person] : world.people) {
            numbers.insert(person.number);
        }
    }
    check(is_there && numbers.size() > 5 && *numbers.rbegin() == static_cast<int>(numbers.size()) - 1, std::format("somebody added before the start stays among {} others, each with a number of their own", numbers.size() - 1));
}

// --- What the events say ---

void testEvents(const Content& content, const WorldMap& map) {
    int by_kind[RIDE_EVENT_KIND_COUNT] = {};
    std::map<std::pair<int, int>, int> downed;  // how often each person of each race fell by somebody's fault
    bool names_person = true, names_rider = true, has_strength = true, has_weapon = true, has_vehicle = true, is_counted = true, follows_touch = true;
    for (int race = 0; race < 6; race++) {
        World world = newRace(content, {.track = content.tracks[static_cast<std::size_t>(race)].id, .people_per_km = 40, .vehicles_per_km = 30, .computer_riders = 13, .seed = static_cast<std::uint32_t>(race + 1)});
        std::map<std::uint32_t, int> people_hit;
        for (int i = 0; i < 90 * 25; i++) {
            const SlotList<Person> before = world.people;
            std::vector<RideEvent> events;
            std::vector<RiderInput> inputs = inputsOf(world);
            for (RiderInput& input : inputs) {
                input.buttons.set(i % 20 < 2 ? RideButton::PUNCH : RideButton::KICK, i % 20 < 2 || i % 20 == 10);
            }
            stepRace(world, map, inputs, events);
            for (const RideEvent& event : events) {
                if (event.kind == RideEventKind::ROADKILL) {
                    by_kind[static_cast<std::size_t>(event.kind)]++;
                    follows_touch = follows_touch && std::ranges::any_of(events, [&](const RideEvent& touch) {
                        return touch.kind == RideEventKind::RIDER_HIT_VEHICLE && touch.rider == event.rider && touch.vehicle == event.vehicle && touch.strength == event.strength;
                    });
                }
                if (event.kind != RideEventKind::HIT_PERSON && event.kind != RideEventKind::PERSON_STRUCK && event.kind != RideEventKind::PERSON_KNOCKED_DOWN &&
                    event.kind != RideEventKind::PERSON_RUN_OVER && event.kind != RideEventKind::PERSON_HIT_BY_VEHICLE) {
                    continue;
                }
                by_kind[static_cast<std::size_t>(event.kind)]++;
                const Person* const person = before.find(event.person) != nullptr ? before.find(event.person) : world.people.find(event.person);
                names_person = names_person && person != nullptr;
                has_strength = has_strength && event.strength > 0;
                const bool is_blow = event.kind == RideEventKind::PERSON_STRUCK || event.kind == RideEventKind::PERSON_KNOCKED_DOWN;
                has_weapon = has_weapon && (event.move != AttackMove::NONE) == is_blow;
                const bool is_vehicle = event.kind == RideEventKind::PERSON_HIT_BY_VEHICLE;
                has_vehicle = has_vehicle && static_cast<bool>(event.vehicle) == is_vehicle;
                names_rider = names_rider && (world.riders.find(event.rider) != nullptr) != is_vehicle;
                if (person != nullptr && (event.kind == RideEventKind::PERSON_KNOCKED_DOWN || event.kind == RideEventKind::PERSON_RUN_OVER || is_vehicle)) {
                    downed[{race, person->number}]++;
                }
                if (event.kind == RideEventKind::PERSON_KNOCKED_DOWN || event.kind == RideEventKind::PERSON_RUN_OVER) {
                    people_hit[event.rider.index]++;
                }
            }
        }
        for (const auto [id, rider] : world.riders) {
            is_counted = is_counted && rider.people_hit == people_hit[id.index] && rider.score == 0;
        }
    }
    const auto count = [&](RideEventKind kind) { return by_kind[static_cast<std::size_t>(kind)]; };
    check(count(RideEventKind::HIT_PERSON) > 20 && count(RideEventKind::PERSON_RUN_OVER) > 20 && count(RideEventKind::PERSON_STRUCK) > 0 && count(RideEventKind::PERSON_KNOCKED_DOWN) > 0 &&
              count(RideEventKind::PERSON_HIT_BY_VEHICLE) > 0,
          std::format("bikes hit people in {} steps, {} are run over, {} blows, {} knocked down by one, {} hit by vehicles", count(RideEventKind::HIT_PERSON), count(RideEventKind::PERSON_RUN_OVER),
                      count(RideEventKind::PERSON_STRUCK), count(RideEventKind::PERSON_KNOCKED_DOWN), count(RideEventKind::PERSON_HIT_BY_VEHICLE)));
    expect(names_person && has_strength, "each event names the person and says how hard it was");
    expect(names_rider && has_weapon && has_vehicle, "and by what: a rider, their weapon and blow, or a vehicle");
    check(std::ranges::all_of(downed, [](const auto& entry) { return entry.second == 1; }), std::format("each of the {} who fell did it once", downed.size()));
    check(count(RideEventKind::ROADKILL) > 0 && follows_touch, std::format("{} riders off their bikes are hit hard by a vehicle", count(RideEventKind::ROADKILL)));
    expect(is_counted, "each rider's count is right, and outside of a ped hunt nobody gets points for it");
}

// --- A ped hunt ---

void testPedHunt(const Content& content, const WorldMap& map) {
    World world = newRace(content, {.mode = GameMode::PED_HUNT, .people_per_km = 6, .players = 3});
    std::vector<RideEvent> events;
    stepRace(world, map, inputsOf(world), events);
    float nearest = 1e9f, furthest = 0;
    for (const auto [id, person] : world.people) {
        nearest = std::min(nearest, distOf(world, person));
        furthest = std::max(furthest, distOf(world, person));
    }
    check(world.people.size() == 4 && nearest > 15, std::format("four stand near the start, {:.0f} to {:.0f} m ahead", nearest, furthest));
    int finish_step = 0;
    bool is_same = true;
    for (int i = 0; i < 600 * 25 && world.race.phase != RacePhase::OVER; i++) {
        stepRace(world, map, inputsOf(world), events);
        for (auto [id, rider] : world.riders) {
            is_same = is_same && (world.race.is_over || rider.score == static_cast<std::uint32_t>(rider.people_hit));
            rider.machine.health = rider.machine.max_health;
        }
        if (finish_step == 0 && finishedCount(world) > 0) {
            finish_step = i;
        }
    }
    int points = 0;
    for (const auto [id, rider] : world.riders) {
        points += static_cast<int>(rider.score);
    }
    check(is_same && points > 0, std::format("{} points, one for each person that somebody knocked over", points));
    check(world.race.phase == RacePhase::OVER && finish_step > 0 && world.race.has_finish_people, std::format("the first at the finish ends it, after {} s", finish_step / 25));
}

// The four at the finish come with the first rider, whom the player here lets go ahead.
void testFinishPeople(const Content& content, const WorldMap& map) {
    constexpr int AT_START = 4;  // the first ones
    int seen[2] = {};
    for (const bool is_on : {true, false}) {
        World world = newRace(content, {.mode = GameMode::PED_HUNT, .people_per_km = 0});
        world.bugs.set(OriginalBug::FINISH_PEOPLE_COME_EARLY, is_on);
        std::vector<RideEvent> events;
        const float finish = finishDist(*content.tracks.find(world.track)->path, world.rules.mode);
        for (int i = 0; i < 600 * 25 && !world.race.has_finish_people && world.race.phase != RacePhase::OVER; i++) {
            stepRace(world, map, inputsOf(world, true), events);
        }
        const bool has_come_early = world.race.has_finish_people;
        expect(has_come_early == is_on, is_on ? "with the original's bug they come with the first rider" : "without it they wait for the first player");
        // Now the player is where the first one was.
        if (!is_on) {
            world = newRace(content, {.mode = GameMode::PED_HUNT, .people_per_km = 0, .computer_riders = 0});
            world.bugs.set(OriginalBug::FINISH_PEOPLE_COME_EARLY, false);
            for (int i = 0; i < 600 * 25 && !world.race.has_finish_people; i++) {
                stepRace(world, map, inputsOf(world), events);
            }
            const float left = finish - world.race.order[0].dist;
            check(left < 401 && left > 340, std::format("then they come {:.0f} m before the player", left));
        }
        stepRace(world, map, inputsOf(world), events);
        for (const auto [id, person] : world.people) {
            seen[is_on ? 1 : 0] += person.number >= AT_START ? 1 : 0;
        }
    }
    check(seen[0] == 4 && seen[1] == 0, std::format("a player far behind finds {} of them, one who is near {}", seen[1], seen[0]));
}

// In the middle of the race, everything that is sent to another PC is enough to go on with.
void testSaved(const Content& content, const WorldMap& map) {
    World world = newRace(content, {.mode = GameMode::PED_HUNT, .people_per_km = 25, .vehicles_per_km = 9, .players = 2});
    std::vector<RideEvent> events;
    const auto ride = [&](World& which, int steps) {
        for (int i = 0; i < steps; i++) {
            events.clear();
            stepRace(which, map, inputsOf(which), events);
        }
    };
    bool is_same = true;
    int people_hit = 0;
    for (int i = 0; i < 6; i++) {
        ride(world, 301);
        World loaded;
        loaded.content = content;
        for (const auto& [key, part] : partsOf(world)) {
            is_same = is_same && setPart(loaded, key, part);
        }
        is_same = is_same && isWhole(loaded, map);
        for (const auto [id, rider] : world.riders) {
            is_same = is_same && loaded.riders.find(id)->people_hit == rider.people_hit;
            people_hit += rider.people_hit;
        }
        World copy = world;
        ride(copy, 500);
        ride(loaded, 500);
        is_same = is_same && partsOf(copy) == partsOf(loaded);
    }
    check(is_same && people_hit > 0 && world.race.people_spawned > 20, std::format("a race with {} people that was saved six times on the way goes on the same, to the last bit", world.race.people_spawned));
}

// On each track, with each mode in turn and one to four players.
void testAllTracks(const Content& content, const WorldMap& map) {
    int spawned = 0, hit = 0, tracks = 0, with_people = 0;
    bool is_whole = true;
    for (std::size_t i = 0; i < content.tracks.size(); i++) {
        World world = newRace(content, {.track = content.tracks[i].id, .mode = static_cast<GameMode>(i % GAME_MODE_COUNT), .people_per_km = 100, .vehicles_per_km = 9, .players = static_cast<int>(i % 4) + 1});
        std::vector<RideEvent> events;
        for (int step = 0; step < 45 * 25; step++) {
            events.clear();
            stepRace(world, map, inputsOf(world), events);
            hit += static_cast<int>(std::ranges::count(events, RideEventKind::PERSON_RUN_OVER, &RideEvent::kind));
        }
        is_whole = is_whole && isWhole(world, map);
        spawned += world.race.people_spawned;
        tracks++;
        with_people += world.race.people_spawned > 0 ? 1 : 0;
        if (world.race.people_spawned == 0) {
            std::printf("      nobody on %s\n", world.track.text().c_str());
        }
    }
    check(is_whole && with_people == tracks && hit > 20, std::format("on {} of {} tracks {} people come, {} are run over", with_people, tracks, spawned, hit));
}

// As many as one can choose, in a race of 64: they all find room, and a step stays short.
void testCrowd(const Content& content, const WorldMap& map) {
    for (const int players : {1, 64}) {
        World world = newRace(content, {.people_per_km = 1000, .vehicles_per_km = 9, .players = players, .computer_riders = 64 - players});
        std::vector<RideEvent> events;
        std::size_t most = 0;
        int hit = 0;
        double worst = 0, total = 0;
        constexpr int STEPS = 100 * 25;
        for (int i = 0; i < STEPS; i++) {
            events.clear();
            const std::vector<RiderInput> inputs = inputsOf(world);
            const auto begin = std::chrono::steady_clock::now();
            stepRace(world, map, inputs, events);
            const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count();
            worst = std::max(worst, ms);
            total += ms;
            most = std::max(most, world.people.size());
            hit += static_cast<int>(std::ranges::count(events, RideEventKind::PERSON_RUN_OVER, &RideEvent::kind));
        }
        std::set<int> numbers;
        for (const auto [id, person] : world.people) {
            numbers.insert(person.number);
        }
        check(most == static_cast<std::size_t>(20 * players) && numbers.size() == world.people.size() && isWhole(world, map),
              std::format("64 riders, {} of them players: at most {} people at once, {} came, {} run over; a step takes {:.2f} ms, at most {:.2f}", players, most, world.race.people_spawned, hit, total / STEPS, worst));
    }
}

// --- Online ---

void testOnline(const Content& content, const WorldMap& map, const char* title, BadNetworkSettings network) {
    std::printf("%s\n", title);
    auto plan = std::make_shared<ScriptPlan>();
    std::set<std::pair<int, int>> people;  // of the first and the second race
    int races = 0;
    bool begins_afresh = true;
    plan->on_step = [&](World& world) {
        if (world.step == 1) {
            races++;
            begins_afresh = begins_afresh && world.people.size() == 4 && world.race.people_spawned == 4;  // those at the start
        }
        for (auto [id, rider] : world.riders) {
            rider.machine.health = rider.machine.max_health;  // crashes for ever
        }
        for (const auto [id, person] : world.people) {
            people.insert({races, person.number});
        }
        if (world.race.phase == RacePhase::RACING && world.step % 60 == 30) {  // the host changes them too
            const Rider& first = *world.riders.find(world.race.order[static_cast<std::size_t>(world.race.leader)].rider);
            const Body& body = first.machine.body;
            addPerson(world, RR_vec3Add(body.pos, RR_vec3Scale(body.axes.x, 40)), body.euler.z, FIRST_PERSON_SKIN + static_cast<int>(world.step / 60) % PERSON_SKIN_COUNT);
            if (world.people.size() > 40) {
                removePerson(world, (*world.people.begin()).id);
            }
        }
    };
    HostSettings settings = raceSettings(6, baseId(TRACK_BAYSIDE));
    settings.content = content;
    settings.map = &map;
    settings.race.rules.mode = GameMode::PED_HUNT;
    settings.race.rules.vehicles_per_km = 9;
    settings.race.rules.people_per_km = 25;
    settings.make_scripts = makeTestScripts(plan);
    Session session(std::move(settings), network);
    const auto join = [&](std::vector<std::string> names) {
        JoinSettings join;
        join.names = std::move(names);
        join.bike = content.bikes[0].id;
        join.network = network;
        session.join(std::move(join));
        session.idle(3);
    };
    // Along the road, now and then across it, and hitting whoever is beside it.
    const auto ride = [&](double seconds) {
        session.run(seconds, [&](TestClient& test_client, std::size_t player) {
            const World& world = test_client.client->world();
            const Rider* const own = test_client.rider(player);
            if (own == nullptr || !own->is_active) {
                return RiderInput{};
            }
            const std::uint32_t time = world.step / 40 + own->machine.racer.index;
            RiderInput input = roadInput(world, *own, static_cast<float>(time % 3) * 3 - 3);
            input.buttons.set(RideButton::PUNCH, world.step % 20 < 2);
            return input;
        });
    };
    join({"Ann", "Bob"});
    join({"Cy"});
    const std::size_t first = session.events().size();
    ride(35);
    join({"Dee"});
    ride(25);
    const auto hits = [&] {
        return std::ranges::count_if(std::span(session.events()).subspan(first),
                                     [](const RideEvent& event) { return event.kind == RideEventKind::PERSON_RUN_OVER || event.kind == RideEventKind::PERSON_KNOCKED_DOWN; });
    };
    const auto hits_before = hits();
    session.checkAgreement();
    // Once more from the start.
    session.host().world().request = RaceRequest{baseId(TRACK_BAYSIDE)};
    ride(35);
    const auto of_race = [&](int race) { return std::ranges::count(people, race, &std::pair<int, int>::first); };
    expect(begins_afresh, "each race begins with the four at the start and nobody from the one before");
    check(races == 2 && hits_before > 3 && hits() > hits_before && of_race(1) > 20 && of_race(2) > 10,
          std::format("{} and {} people in two races, {} and {} knocked over", of_race(1), of_race(2), hits_before, hits() - hits_before));
    session.checkAgreement();
}

}  // namespace

int main(int argument_count, char** arguments) {
    startTests(argument_count, arguments);
    if (std::string(TEST_ROM).empty()) {
        std::puts("skipped: no ROM");
        return finishTest("people_test");
    }
    const std::optional<Assets> assets = loadAssets(readWholeFile(TEST_ROM));
    expect(assets.has_value(), "the ROM gives its assets");
    if (assets) {
        const Content content = raceContent(*assets);
        testAdded(content, assets->world);
        testAddedEarly(content, assets->world);
        testEvents(content, assets->world);
        testPedHunt(content, assets->world);
        testFinishPeople(content, assets->world);
        testSaved(content, assets->world);
        testAllTracks(content, assets->world);
        testCrowd(content, assets->world);
        testOnline(content, assets->world, "Online, no lag", GOOD_NETWORK);
        testOnline(content, assets->world, "Online, 50 ms each way +-10 ms, 5% lost", FAR_NETWORK);
        testOnline(content, assets->world, "Online, 100 ms each way +-30 ms, 10% lost, 5% twice, 5% out of order", WORSE_NETWORK);
    }
    return finishTest("people_test");
}
