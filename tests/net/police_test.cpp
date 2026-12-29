// The police on bikes: do they come, wait, chase, bust and come again as they should, what do a race's events say about them, and
// how does a race go in which players are the police? And online: does everybody have the same police, also who joins late and
// after the race began anew? Needs the ROM, for its roads.
#include "session.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <format>
#include <functional>
#include <limits>
#include <map>
#include <set>

#include "../assets/read_file.hpp"
#include "../road_input.hpp"
#include "assets/asset_names.hpp"
#include "assets/assets.hpp"
#include "game/physics/bike_contacts.hpp"
#include "game/race/police.hpp"
#include "game/race/race.hpp"
#include "game/race/race_content.hpp"
#include "game/race/race_step.hpp"
#include "game/race/racer_info.hpp"
#include "game/race/rules.hpp"
#include "game/race/score.hpp"
#include "game/riders/pick.hpp"
#include "net/world_parts.hpp"

namespace {

constexpr int RATE = 25;

struct Setting {
    TextId track = baseId(TRACK_BAYSIDE);
    GameMode mode = GameMode::THRASH;
    int police = 3;
    float police_per_km = 1;
    int players = 1;
    int computer_riders = 6;
    float vehicles_per_km = 0;
    std::uint32_t seed = 1;
};

World newRace(const Content& content, const Setting& setting) {
    World world;
    world.content = content;
    world.random.seed = setting.seed;
    world.rules.mode = setting.mode;
    world.rules.level = setting.mode == GameMode::COP ? RaceLevel::COP : RaceLevel::LEVEL_2;
    world.rules.police.most_riders = setting.police;
    world.rules.police.per_km = setting.police_per_km;
    world.rules.vehicles_per_km = setting.vehicles_per_km;
    world.rules.computer_riders.count = setting.computer_riders;
    expect(startRace(world, setting.track), "a race");
    for (int i = 0; i < setting.players; i++) {
        const RiderId id = addRider(world, std::format("Player {}", i), content.bikes[0].id, RiderControl::PLAYER);
        dressPolice(world, *world.riders.find(id));
    }
    addComputerRiders(world);
    return world;
}

enum class Players { RIDE, WAIT, HIT };

// Along the road, or standing at the start. Whoever hits rides at the next one and strikes all the time.
std::vector<RiderInput> inputsOf(const World& world, Players what = Players::RIDE) {
    std::vector<RiderInput> inputs(world.riders.slotCount());
    for (const auto [id, rider] : world.riders) {
        if (rider.control != RiderControl::PLAYER || what == Players::WAIT) {
            continue;
        }
        float offset = static_cast<float>((world.step / 40 + id.index) % 3) * 3 - 3;
        const Rider* const nearest = world.riders.find(rider.body.nearest);
        if (what == Players::HIT && nearest != nullptr && rider.body.nearest_distance < 60) {
            offset = nearest->path.road_offset + 0.8f;
        }
        RiderInput& input = inputs[id.index];
        input = roadInput(world, rider, offset);
        input.buttons.set(RideButton::PUNCH, what == Players::HIT && world.step % 12 < 2);
    }
    return inputs;
}

bool isComputersCop(const Rider& rider) { return rider.info.is_cop && rider.control == RiderControl::COMPUTER; }

// How many of the computer's police are on the road.
int policeOut(const World& world) {
    int count = 0;
    for (const auto [id, rider] : world.riders) {
        count += isComputersCop(rider) && rider.is_active ? 1 : 0;
    }
    return count;
}

int countOf(const std::vector<RideEvent>& events, RideEventKind kind) { return static_cast<int>(std::ranges::count(events, kind, &RideEvent::kind)); }

void heal(World& world) {
    for (auto [id, rider] : world.riders) {
        rider.machine.health = rider.machine.max_health;
    }
}

float distOf(const World& world, RiderId id) { return std::ranges::find(world.race.order, id, &TrackPos::rider)->dist; }

// --- Coming and going ---

void testComing(const Content& content, const WorldMap& map) {
    World world = newRace(content, {.players = 2});
    const std::size_t riders = world.riders.size();
    std::vector<RideEvent> events;
    stepRace(world, map, inputsOf(world), events);
    check(riders == 2 + 6 + 3 && policeOut(world) == 0 && racersLeft(world) == 8, "three police belong to a race of eight, and none is there at the start");
    int came = 0, most = 0, sirens = 0;
    bool waits = true, is_ahead = true, stays_out = true, is_told = true;
    std::set<std::uint32_t> on;
    std::set<std::uint32_t> waiting;
    int left = 0;
    for (int i = 0; i < 250 * RATE && world.race.phase != RacePhase::OVER; i++) {
        events.clear();
        const float leader = world.race.order.empty() ? 0 : distOf(world, world.race.order[static_cast<std::size_t>(std::max(world.race.leader, 0))].rider);
        stepRace(world, map, inputsOf(world), events);
        heal(world);
        for (const RideEvent& event : events) {
            const Rider& rider = *world.riders.find(event.rider);
            if (event.kind == RideEventKind::COP_COMES) {
                came++;
                is_ahead = is_ahead && std::fabs(distOf(world, event.rider) - leader - 333) < 40;
                waits = waits && rider.controls_filter == ControlsFilter::WAIT_FOR_LEADER && rider.machine.body.speed < 1;
                waiting.insert(event.rider.index);
            }
            if (event.kind == RideEventKind::SIREN_ON || event.kind == RideEventKind::SIREN_OFF) {
                const bool is_on = event.kind == RideEventKind::SIREN_ON;
                is_told = is_told && on.contains(event.rider.index) != is_on;
                is_on ? static_cast<void>(on.insert(event.rider.index)) : static_cast<void>(on.erase(event.rider.index));
                sirens++;
            }
        }
        for (const auto [id, rider] : world.riders) {
            if (isComputersCop(rider)) {
                stays_out = stays_out && !rider.info.racing && !rider.info.finished && !rider.info.wrecked && !rider.is_out && rider.score == 0;
                is_told = is_told && on.contains(id.index) == rider.is_active;
                if (waiting.contains(id.index) && rider.controls_filter == ControlsFilter::NONE && rider.machine.body.speed > 10) {
                    waiting.erase(id.index);
                    left++;
                }
            }
        }
        most = std::max(most, policeOut(world));
    }
    check(came >= 3 && most == 3 && left >= 2, std::format("{} times one came, at most {} were out, and {} set off after somebody", came, most, left));
    expect(is_ahead && waits, "each about 333 m ahead of the leading player, where they stand and wait");
    check(is_told && sirens >= 3, "whose siren is on is told once when it changes");
    check(stays_out && world.race.phase == RacePhase::OVER, "they are never in the race themselves, and it ends without them");
}

void testCalls(const Content& content, const WorldMap& map) {
    World world = newRace(content, {.police = 0, .police_per_km = 0});
    std::vector<RideEvent> events;
    const auto step = [&](int steps, Players what = Players::RIDE) {
        for (int i = 0; i < steps; i++) {
            events.clear();
            stepRace(world, map, inputsOf(world, what), events);
            heal(world);
        }
    };
    const auto call = [&](float dist) {
        events.clear();
        Ride ride(world, map, makeStepLength(1.0f / RATE), events);
        return addPolice(ride, dist);
    };
    expect(!call(500), "nobody comes before the race is set up");
    step(20 * RATE);
    expect(policeOut(world) == 0, "a race without police");
    const float own = distOf(world, {0, 1});
    const RiderId ahead = call(own + 150);
    check(ahead && policeOut(world) == 1 && countOf(events, RideEventKind::COP_COMES) == 1 && distOf(world, ahead) - own > 149, "by a call one comes, 150 m ahead");
    const RiderId behind = call(own - 60);
    const RiderId at_end = call(1e6f);
    check(behind && behind != ahead && policeOut(world) >= 2, "and another one behind");
    expect(!at_end || isWhole(world, map), "a place beyond the track does no harm");
    expect(!call(std::numeric_limits<float>::quiet_NaN()), "and no number brings nobody");
    step(5 * RATE);
    check(world.riders.find(behind)->controls_filter == ControlsFilter::NONE && world.riders.find(behind)->machine.body.speed > 5, "that one sets off at once");
    const std::size_t riders = world.riders.size();
    removePolice(world, ahead);
    removePolice(world, {0, 1});
    expect(!world.riders.find(ahead)->is_active && world.riders.find(RiderId{0, 1})->is_active, "the police leave by a call, others don't");
    step(1);
    check(countOf(events, RideEventKind::SIREN_OFF) == 1, "with their siren");
    step(RATE);
    const RiderId again = call(distOf(world, {0, 1}) + 200);
    check(again == ahead && world.riders.size() == riders, "and the same one comes again");
    for (int i = 0; i < 60; i++) {
        call(distOf(world, {0, 1}) + 100 + 10 * static_cast<float>(i));
    }
    step(10 * RATE);
    check(policeOut(world) >= 55 && isWhole(world, map), std::format("{} at once are no problem either", policeOut(world)));
}

// How long they chase is a value.
void testGivingUp(const Content& content, const WorldMap& map) {
    for (const float seconds : {0.0f, 8.0f}) {
        World world = newRace(content, {.police = 1, .police_per_km = 1});
        world.rules.police.chase_seconds = seconds;
        std::vector<RideEvent> events;
        int came = 0, given_up = 0;
        for (int i = 0; i < 150 * RATE && world.race.phase != RacePhase::OVER; i++) {
            events.clear();
            stepRace(world, map, inputsOf(world), events);
            heal(world);
            came += countOf(events, RideEventKind::COP_COMES);
            for (const auto [id, rider] : world.riders) {
                given_up += isComputersCop(rider) && rider.controls_filter == ControlsFilter::NO_CONTROLS ? 1 : 0;
            }
        }
        check(seconds == 0 ? given_up == 0 && came >= 1 : given_up > 0 && came >= 2,
              seconds == 0 ? "they never give up, as in the original" : std::format("or after {:.0f} s, and then come again further on: {} times", seconds, came));
    }
}

// --- Busted ---

struct Busts {
    int count = 0, by_cars = 0;
    bool names_both = true, comes_once = true, is_out = true, is_last = true;
};

// The police rides beside everybody and knocks them out with every blow.
void testBusts(const Content& content, const WorldMap& map) {
    std::set<std::pair<int, std::uint32_t>> victims;
    Busts busts;
    int races_over = 0, player_busted = 0, nearest = 0;
    float shortest = 1e9f, longest = 0;
    for (int race = 0; race < 12; race++) {
        World world = newRace(content, {.police = 6, .police_per_km = 4, .seed = static_cast<std::uint32_t>(race + 1)});
        std::vector<RideEvent> events;
        int busted_at = -1;
        int step = 0;
        for (; step < 250 * RATE && world.race.phase != RacePhase::OVER; step++) {
            for (auto [id, rider] : world.riders) {
                if (!rider.info.is_cop) {
                    rider.body.health = std::min(rider.body.health, 1.0f);
                }
            }
            events.clear();
            stepRace(world, map, inputsOf(world), events);
            heal(world);
            for (const RideEvent& event : events) {
                nearest += event.kind == RideEventKind::COP_NEAR ? 1 : 0;
                if (event.kind != RideEventKind::BUSTED) {
                    continue;
                }
                const Rider* const victim = world.riders.find(event.rider);
                const Rider* const cop = world.riders.find(event.other);
                busts.count++;
                // The HUD shows the last message: "Busted by", not "K.O.ed by".
                const std::size_t place = static_cast<std::size_t>(&event - events.data());
                busts.is_last = busts.is_last && std::none_of(events.begin() + static_cast<std::ptrdiff_t>(place), events.end(), [&](const RideEvent& later) {
                    return later.kind == RideEventKind::KNOCKED_OUT && later.rider == event.rider;
                });
                busts.names_both = busts.names_both && victim != nullptr && cop != nullptr && cop->info.is_cop && !victim->info.is_cop;
                busts.comes_once = busts.comes_once && victims.insert({race, event.rider.index}).second;
                busts.is_out = busts.is_out && victim->info.busted && !victim->info.racing && victim->is_out;
                if (victim->control == RiderControl::PLAYER) {
                    player_busted++;
                    busted_at = step;
                }
            }
        }
        races_over += world.race.phase == RacePhase::OVER ? 1 : 0;
        if (busted_at >= 0) {
            shortest = std::min(shortest, static_cast<float>(step - busted_at) / RATE);
            longest = std::max(longest, static_cast<float>(step - busted_at) / RATE);
        }
    }
    check(busts.count > 5 && nearest > 0, std::format("{} are busted in 12 races, {} of them the player; for {} steps one was close enough to shout", busts.count, player_busted, nearest));
    expect(busts.names_both && busts.comes_once && busts.is_out, "each once, with the name of who did it, and is out of the race");
    expect(busts.is_last, "which is told after the knock-out");
    check(races_over == 12 && player_busted > 0 && shortest > 4 && longest < 12, std::format("a busted player's race is over after {:.1f} to {:.1f} s", shortest, longest));
}

// Of several players the others go on.
void testBustedAmongOthers(const Content& content, const WorldMap& map) {
    World world = newRace(content, {.police = 1, .players = 3});
    std::vector<RideEvent> events;
    const auto ride = [&](int steps) {
        for (int i = 0; i < steps && world.race.phase != RacePhase::OVER; i++) {
            events.clear();
            stepRace(world, map, inputsOf(world), events);
            heal(world);
        }
    };
    const auto bust = [&](std::uint32_t number) {
        Rider* cop = nullptr;
        for (auto [id, rider] : world.riders) {
            cop = isComputersCop(rider) ? &rider : cop;
        }
        Ride ride_now(world, map, makeStepLength(1.0f / RATE), events);
        Rider& victim = *world.riders.find({number, 1});
        bustRider(ride_now, victim, *cop);
        RR_bikeCrash(ride_now, victim.machine);
    };
    ride(15 * RATE);
    bust(0);
    ride(12 * RATE);
    expect(world.race.phase == RacePhase::RACING && playersLeft(world) == 2, "with one of three players busted the race goes on");
    bust(1);
    ride(12 * RATE);
    expect(world.race.phase == RacePhase::RACING && playersLeft(world) == 1, "with two as well");
    bust(2);
    ride(12 * RATE);
    expect(world.race.phase == RacePhase::OVER, "with the last one it is over");
}

// The original has no police in the arenas. Here they are only in the way: who is it is always somebody in the race, and the
// points of the police end nothing. They seldom catch anybody there by themselves, so the test does it for them.
void testGames(const Content& content, const WorldMap& map) {
    const auto bust = [&](World& world, std::vector<RideEvent>& events, const std::function<bool(const Rider&)>& is_wanted) {
        Rider* cop = nullptr;
        Rider* victim = nullptr;
        for (auto [id, rider] : world.riders) {
            cop = isComputersCop(rider) ? &rider : cop;
            victim = rider.info.racing && is_wanted(rider) ? &rider : victim;
        }
        if (cop == nullptr || victim == nullptr) {
            return false;
        }
        Ride ride(world, map, makeStepLength(1.0f / RATE), events);
        RR_scoreKnockout(ride, *cop, *victim);
        bustRider(ride, *victim, *cop);
        RR_bikeCrash(ride, victim->machine);
        return true;
    };
    int busted_it = 0, over = 0, passed = 0;
    bool is_one_it = true, tells_of_police = false;
    constexpr int GAMES = 24;
    for (std::uint32_t seed = 1; seed <= GAMES; seed++) {
        World world = newRace(content, {.track = baseId(TRACK_SEWERS), .mode = GameMode::TAG, .police = 8, .police_per_km = 20, .players = static_cast<int>(seed % 4) + 1, .computer_riders = 3, .seed = seed});
        std::vector<RideEvent> events;
        for (int step = 0; step < 120 * RATE && world.race.phase != RacePhase::OVER; step++) {
            events.clear();
            if (step % (12 * RATE) == 11 * RATE && racersLeft(world) >= 2) {  // the last one is left alone
                busted_it += bust(world, events, [](const Rider& rider) { return rider.info.is_it; }) ? 1 : 0;
            }
            stepRace(world, map, inputsOf(world, Players::HIT), events);
            for (const auto [id, rider] : world.riders) {
                tells_of_police = tells_of_police || (rider.info.is_it && rider.info.is_cop);
            }
            passed += countOf(events, RideEventKind::TAGGED);
            for (const RideEvent& event : events) {
                tells_of_police = tells_of_police || (event.kind == RideEventKind::TAGGED && (world.riders.find(event.rider)->info.is_cop || world.riders.find(event.other)->info.is_cop));
            }
            if (!world.race.is_over && racersLeft(world) > 0) {
                int count = 0;
                for (const auto [id, rider] : world.riders) {
                    count += rider.info.is_it ? (rider.info.racing ? 1 : 100) : 0;
                }
                is_one_it = is_one_it && count == 1;
            }
        }
        over += world.race.phase == RacePhase::OVER ? 1 : 0;
    }
    check(is_one_it && busted_it > 24, std::format("in {} games of tag it is always one of those in the race, also after {} of them were busted; passed on {} times", GAMES, busted_it, passed));
    // A knock-out, a crash and a touch would pass it on.
    World tag = newRace(content, {.track = baseId(TRACK_SEWERS), .mode = GameMode::TAG, .police = 8, .police_per_km = 20, .computer_riders = 3});
    std::vector<RideEvent> tag_events;
    for (int step = 0; step < 8 * RATE; step++) {
        stepRace(tag, map, inputsOf(tag), tag_events);
    }
    tag_events.clear();
    Ride tag_ride(tag, map, makeStepLength(1.0f / RATE), tag_events);
    Rider* it = nullptr;
    Rider* cop = nullptr;
    for (auto [id, rider] : tag.riders) {
        it = rider.info.is_it ? &rider : it;
        cop = rider.info.is_cop ? &rider : cop;
    }
    RR_scoreKnockout(tag_ride, *it, *cop);
    RR_scoreCrash(tag_ride, *it, *cop);
    RR_tagPass(tag_ride, *it, *cop);
    expect(!tells_of_police && tag_events.empty() && it->info.is_it && !cop->info.is_it, "and nobody passes it on to the police");
    check(over == GAMES, std::format("{} of them end when nobody is left to play with", over));
    World world = newRace(content, {.track = baseId(TRACK_SEWERS), .mode = GameMode::DEATHMATCH, .police = 1, .police_per_km = 20, .players = 2, .computer_riders = 20});
    std::vector<RideEvent> events;
    int busted = 0;
    const auto is_computers = [](const Rider& rider) { return rider.control == RiderControl::COMPUTER; };
    for (int step = 0; step < 60 * RATE; step++) {
        for (auto [id, rider] : world.riders) {
            rider.score = rider.info.is_cop ? rider.score : 0;
        }
        events.clear();
        if (step % (3 * RATE) == 2 * RATE && step > 5 * RATE && busted < 12) {
            busted += bust(world, events, is_computers) ? 1 : 0;
        }
        stepRace(world, map, inputsOf(world), events);
    }
    check(busted == 12 && world.race.phase == RacePhase::RACING && !world.race.is_over, std::format("in a deathmatch the {} whom the police bust are no points that end it", busted));
}

// Who leads, whom the computer's riders look at and from whom mods count metres, is somebody in the race.
void testLeader(const Content& content, const WorldMap& map) {
    for (const int computer_riders : {0, 1, 2}) {
        World world = newRace(content, {.track = baseId(TRACK_SEWERS), .mode = GameMode::DEATHMATCH, .police = 8, .police_per_km = 20, .computer_riders = computer_riders});
        std::vector<RideEvent> events;
        bool is_racer = true;
        int police_in_front = 0;
        const auto at = [&](int number) { return world.riders.find(world.race.order[static_cast<std::size_t>(number)].rider); };
        for (int step = 0; step < 40 * RATE; step++) {
            stepRace(world, map, inputsOf(world), events);
            is_racer = is_racer && at(world.race.leader)->info.racing;
            police_in_front += at(world.race.front)->info.is_cop ? 1 : 0;
        }
        expect(is_racer, "round and round, no police lead the race");
        check(police_in_front == 0, std::format("nor are they its front, whom the police cars chase: {} steps", police_in_front));
    }
}

// Whoever is called before the start waits like the others.
void testCalledEarly(const Content& content, const WorldMap& map) {
    World world = newRace(content, {.police = 0, .police_per_km = 0});
    std::vector<RideEvent> events;
    stepRace(world, map, inputsOf(world), events);
    Ride ride(world, map, makeStepLength(1.0f / RATE), events);
    const RiderId cop = addPolice(ride, 300);
    expect(static_cast<bool>(cop) && world.race.phase == RacePhase::COUNTDOWN, "one is called during the countdown");
    while (world.race.phase == RacePhase::COUNTDOWN || world.race.time < 2) {
        stepRace(world, map, inputsOf(world), events);
    }
    const Rider& waiting = *world.riders.find(cop);
    expect(waiting.controls_filter == ControlsFilter::WAIT_FOR_LEADER && waiting.machine.engine_off && waiting.machine.body.speed < 1, "and still waits after the start");
    for (int i = 0; i < 25 * RATE; i++) {
        stepRace(world, map, inputsOf(world), events);
        heal(world);
    }
    expect(world.riders.find(cop)->controls_filter == ControlsFilter::NONE, "until the first rider has passed");
}

// --- Players as the police ---

void testCopMode(const Content& content, const WorldMap& map) {
    for (const int players : {1, 4}) {
        int busted = 0, points = 0, over = 0, shouts = 0;
        bool is_right = true, are_dressed = true, is_ended_right = true, others_go_on = players == 1;
        std::map<std::string, int> ends;
        for (int race = 0; race < 10; race++) {
            World world = newRace(content, {.mode = GameMode::COP, .police = race % 2, .players = players, .seed = static_cast<std::uint32_t>(race + 1)});
            for (const auto [id, rider] : world.riders) {
                if (rider.control == RiderControl::PLAYER) {
                    are_dressed = are_dressed && isPoliceBike(rider.bike) && rider.figure != originalFigure(0);
                }
            }
            std::vector<RideEvent> events;
            int here = 0;
            for (int i = 0; i < 400 * RATE && world.race.phase != RacePhase::OVER; i++) {
                std::vector<RiderInput> inputs = inputsOf(world, Players::HIT);
                for (RiderInput& input : inputs) {
                    input.buttons.set(RideButton::TAUNT, i % 200 == 50);
                }
                for (auto [id, rider] : world.riders) {
                    if (!rider.info.is_cop) {
                        rider.body.health = std::min(rider.body.health, 4.0f);
                    }
                    // Every other race is without broken bikes: one crash would be the end.
                    if (race % 2 == 0) {
                        rider.machine.health = rider.machine.max_health;
                    }
                }
                events.clear();
                stepRace(world, map, inputs, events);
                here += countOf(events, RideEventKind::BUSTED);
                shouts += countOf(events, RideEventKind::COP_SHOUT);
                int out = 0;
                for (const auto [id, rider] : world.riders) {
                    is_right = is_right && (rider.control != RiderControl::PLAYER || (rider.info.is_cop && !rider.info.racing && !rider.info.busted));
                    out += rider.control == RiderControl::PLAYER && rider.is_out ? 1 : 0;
                }
                others_go_on = others_go_on || (out > 0 && out < players && !world.race.is_over && world.race.phase == RacePhase::RACING);
            }
            int score = 0, broken = 0;
            for (const auto [id, rider] : world.riders) {
                score += rider.control == RiderControl::PLAYER ? static_cast<int>(rider.score) : 0;
                broken += rider.control == RiderControl::PLAYER && (rider.is_out || rider.machine.health <= 0) ? 1 : 0;
            }
            const bool all_out = racersLeft(world) == 0, one_escaped = finishedCount(world) > 0;
            is_ended_right = is_ended_right && (all_out || one_escaped || broken == players);
            ends[one_escaped ? "at the finish" : all_out ? "nobody left" : "bikes broken"]++;
            busted += here;
            points += score;
            over += world.race.phase == RacePhase::OVER ? 1 : 0;
        }
        std::string how;
        for (const auto& [end, count] : ends) {
            how += std::format(" {} {},", count, end);
        }
        check(busted > 5 && points > 0 && points <= busted && over == 10, std::format("{} as the police: {} busted in 10 races, {} points;{} {} shouts", players, busted, points, how, shouts));
        expect(is_right && are_dressed && is_ended_right, "in uniform, not in the race themselves; it ends at the finish, when all are caught or all bikes are broken");
        expect(shouts > 0, "they can shout");
        check(others_go_on, players == 1 ? "alone nobody goes on" : "when one bike is broken the others go on");
    }
}

// The two ends of Cop mode that a ride seldom gets to: all are caught, or all players' bikes are broken.
void testCopModeEnds(const Content& content, const WorldMap& map) {
    for (const int players : {1, 2, 4}) {
        for (const bool are_caught : {true, false}) {
            World world = newRace(content, {.mode = GameMode::COP, .police = 1, .players = players});
            std::vector<RideEvent> events;
            const auto ride = [&](int steps) {
                for (int i = 0; i < steps && world.race.phase != RacePhase::OVER; i++) {
                    events.clear();
                    stepRace(world, map, inputsOf(world), events);
                    for (auto [id, rider] : world.riders) {
                        rider.machine.health = rider.machine.health > 0 ? rider.machine.max_health : rider.machine.health;
                    }
                }
            };
            ride(12 * RATE);
            Rider& catcher = *world.riders.find({static_cast<std::uint32_t>(players - 1), 1});  // anybody of them, not only the first
            Ride now(world, map, makeStepLength(1.0f / RATE), events);
            bool goes_on = true;
            if (are_caught) {
                for (auto [id, rider] : world.riders) {
                    goes_on = goes_on && !world.race.is_over;
                    if (rider.info.racing) {
                        RR_scoreCrash(now, catcher, rider);
                        ride(1);
                    }
                }
            } else {
                for (int i = 0; i < players; i++) {
                    Rider& rider = *world.riders.find({static_cast<std::uint32_t>(i), 1});
                    goes_on = goes_on && !world.race.is_over && world.race.phase == RacePhase::RACING;
                    rider.machine.health = -1;
                    RR_bikeCrash(now, rider.machine);
                    ride(7 * RATE);
                }
            }
            const bool ends = world.race.is_over;
            ride(12 * RATE);
            const std::size_t racers = 6;
            const std::size_t busted = static_cast<std::size_t>(bustedCount(world));
            check(goes_on && ends && world.race.phase == RacePhase::OVER && (are_caught ? busted == racers && catcher.score == racers : busted < racers),
                  std::format("{} as the police: over when {}, and not before", players, are_caught ? "all six are caught" : "all their bikes are broken"));
        }
    }
}

// The original brings players who are far behind to the others. The police have to get there by themselves.
void testNoCatchingUp(const Content& content, const WorldMap& map) {
    for (const GameMode mode : {GameMode::THRASH, GameMode::COP}) {
        World world = newRace(content, {.mode = mode, .police = 0, .players = 2});
        std::vector<RideEvent> events;
        float farthest = 0;
        for (int i = 0; i < 60 * RATE && world.race.phase != RacePhase::OVER; i++) {
            std::vector<RiderInput> inputs = inputsOf(world);
            inputs[1] = {};  // stays at the start
            events.clear();
            stepRace(world, map, inputs, events);
            heal(world);
            farthest = std::max(farthest, distOf(world, {1, 1}));
        }
        check(mode == GameMode::COP ? farthest < 100 : farthest > 500, std::format("whoever stands still for a minute is {:.0f} m further {}", farthest, mode == GameMode::COP ? "as the police" : "in a race"));
    }
}

// On a circuit the track goes on after the first round.
void testLaterRounds(const Content& content, const WorldMap& map) {
    World world = newRace(content, {.track = baseId(TRACK_SEWERS), .mode = GameMode::THREE_LAPS, .police = 0, .police_per_km = 0});
    std::vector<RideEvent> events;
    stepRace(world, map, inputsOf(world), events);
    Ride ride(world, map, makeStepLength(1.0f / RATE), events);
    for (const float rounds : {0.5f, 1.5f, 2.4f}) {
        const float wished = rounds * ride.path.lap_length;
        const RiderId cop = addPolice(ride, wished);
        const float dist = cop ? distOf(world, cop) : -1;
        expect(std::fabs(dist - wished) < 60, std::format("called to {:.0f} m of a race with rounds of {:.0f} m they stand at {:.0f} m", wished, ride.path.lap_length, dist).c_str());
    }
}

// --- Many, and everywhere ---

void testMany(const Content& content, const WorldMap& map) {
    World world = newRace(content, {.police = MOST_POLICE_RIDERS, .police_per_km = 30, .players = 4, .computer_riders = 150, .vehicles_per_km = 9});
    std::vector<RideEvent> events;
    int most = 0;
    double total = 0, worst = 0;
    constexpr int STEPS = 90 * RATE;
    for (int i = 0; i < STEPS; i++) {
        const std::vector<RiderInput> inputs = inputsOf(world);
        events.clear();
        const auto begin = std::chrono::steady_clock::now();
        stepRace(world, map, inputs, events);
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count();
        worst = std::max(worst, ms);
        total += ms;
        heal(world);
        most = std::max(most, policeOut(world));
    }
    check(most > 20 && isWhole(world, map), std::format("{} riders, {} police out at once: a step takes {:.2f} ms, at most {:.2f}", world.riders.size(), most, total / STEPS, worst));
}

void testAllTracks(const Content& content, const WorldMap& map) {
    int came = 0, tracks = 0;
    bool is_whole = true;
    constexpr int MODES = GAME_MODE_COUNT - 1;  // without FREE_ROAM, the last one, which has no police
    for (std::size_t i = 0; i < content.tracks.size(); i++) {
        World world = newRace(content, {.track = content.tracks[i].id, .mode = static_cast<GameMode>(i % MODES), .police = 3, .police_per_km = 5, .players = static_cast<int>(i % 4) + 1});
        std::vector<RideEvent> events;
        int here = 0;
        for (int step = 0; step < 60 * RATE && world.race.phase != RacePhase::OVER; step++) {
            events.clear();
            stepRace(world, map, inputsOf(world), events);
            heal(world);
            here += countOf(events, RideEventKind::COP_COMES);
        }
        is_whole = is_whole && isWhole(world, map);
        came += here;
        tracks += here > 0 ? 1 : 0;
        if (here == 0) {
            std::printf("      no police on %s\n", world.track.text().c_str());
        }
    }
    check(is_whole && tracks == static_cast<int>(content.tracks.size()), std::format("on {} of {} tracks police come, {} times", tracks, content.tracks.size(), came));
}

// --- Sent to another PC ---

void testSaved(const Content& content, const WorldMap& map) {
    for (const GameMode mode : {GameMode::THRASH, GameMode::COP}) {
        World world = newRace(content, {.mode = mode, .police = 4, .police_per_km = 3, .players = 2, .vehicles_per_km = 5});
        std::vector<RideEvent> events;
        const auto ride = [&](World& which, int steps) {
            for (int i = 0; i < steps; i++) {
                events.clear();
                stepRace(which, map, inputsOf(which, Players::HIT), events);
                heal(which);
            }
        };
        bool is_same = true;
        int most = 0;
        for (int i = 0; i < 6; i++) {
            ride(world, 301);
            most = std::max(most, policeOut(world));
            World loaded;
            loaded.content = content;
            for (const auto& [key, part] : partsOf(world)) {
                is_same = is_same && setPart(loaded, key, part);
            }
            is_same = is_same && isWhole(loaded, map) && loaded.rules.police == world.rules.police;
            World copy = world;
            ride(copy, 400);
            ride(loaded, 400);
            is_same = is_same && partsOf(copy) == partsOf(loaded);
        }
        check(is_same && most > 0, std::format("{}: a race with {} police that was saved six times goes on the same, to the last bit", mode == GameMode::COP ? "Cop mode" : "racing", most));
    }
}

// A hostile host's numbers.
void testHostileRules(const Content& content, const WorldMap& map) {
    World world = newRace(content, {});
    std::vector<RideEvent> events;
    stepRace(world, map, inputsOf(world), events);
    expect(isWhole(world, map), "a race as it is is whole");
    constexpr float NOT_A_NUMBER = std::numeric_limits<float>::quiet_NaN(), ENDLESS = std::numeric_limits<float>::infinity();
    const std::vector<std::pair<const char*, std::function<void(PoliceRules&)>>> changes = {
        {"riders below 0", [](PoliceRules& police) { police.most_riders = -1; }},
        {"a million riders", [](PoliceRules& police) { police.most_riders = 1000000; }},
        {"no number for each kilometre", [](PoliceRules& police) { police.per_km = NOT_A_NUMBER; }},
        {"endless for each kilometre", [](PoliceRules& police) { police.per_km = ENDLESS; }},
        {"a place far behind", [](PoliceRules& police) { police.ahead = -1e9f; }},
        {"a place endlessly far", [](PoliceRules& police) { police.ahead = ENDLESS; }},
        {"back before the crash", [](PoliceRules& police) { police.back_after = -1; }},
        {"a chase without a number", [](PoliceRules& police) { police.chase_seconds = NOT_A_NUMBER; }},
        {"too many cars", [](PoliceRules& police) { police.most_cars = 1 << 30; }},
        {"a share below 0", [](PoliceRules& police) { police.car_share = -1; }},
        {"a car chase without a number", [](PoliceRules& police) { police.car_chase_seconds = NOT_A_NUMBER; }},
        {"endlessly fast cars", [](PoliceRules& police) { police.car_speed = ENDLESS; }},
    };
    for (const auto& [what, change] : changes) {
        World bad = world;
        change(bad.rules.police);
        expect(!isWhole(bad, map), what);
    }
}

// --- Online ---

int s_busted_online = 0;

void testOnline(const Content& content, const WorldMap& map, const char* title, GameMode mode, BadNetworkSettings network) {
    std::printf("%s\n", title);
    auto plan = std::make_shared<ScriptPlan>();
    int races = 0, most = 0;
    bool heals = true;
    bool begins_afresh = true, are_police = true;
    plan->on_step = [&](World& world) {
        if (world.step == 1) {
            races++;
            begins_afresh = begins_afresh && policeOut(world) == 0;
        }
        for (auto [id, rider] : world.riders) {
            rider.machine.health = heals ? rider.machine.max_health : rider.machine.health;
            if (heals && !rider.info.is_cop) {
                rider.body.health = std::min(rider.body.health, 1.0f);  // so that some are busted
            }
            if (rider.player != 0) {
                are_police = are_police && rider.info.is_cop == (mode == GameMode::COP) && isPoliceBike(rider.bike) == (mode == GameMode::COP);
            }
        }
        most = std::max(most, policeOut(world));
    };
    HostSettings settings = raceSettings(8, baseId(TRACK_BAYSIDE));
    settings.content = content;
    settings.map = &map;
    settings.race.rules.mode = mode;
    settings.race.rules.level = mode == GameMode::COP ? RaceLevel::COP : RaceLevel::LEVEL_2;
    settings.race.rules.vehicles_per_km = 5;
    settings.race.rules.police.most_riders = 4;
    settings.race.rules.police.per_km = 6;
    settings.race.rules.police.chase_seconds = 20;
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
    const auto ride = [&](double seconds) {
        session.run(seconds, [&](TestClient& test_client, std::size_t player) {
            const World& world = test_client.client->world();
            const Rider* const own = test_client.rider(player);
            if (own == nullptr || !own->is_active) {
                return RiderInput{};
            }
            const std::uint32_t time = world.step / 40 + own->machine.racer.index;
            const Rider* const nearest = world.riders.find(own->body.nearest);
            const bool is_after = nearest != nullptr && own->body.nearest_distance < 60;
            RiderInput input = roadInput(world, *own, is_after ? nearest->path.road_offset + 0.8f : static_cast<float>(time % 3) * 3 - 3);
            const std::uint32_t moment = world.step % 200;
            input.buttons.set(RideButton::PUNCH, moment < 150 && moment % 12 < 2);
            input.buttons.set(RideButton::TAUNT, moment > 180 && moment < 185);  // when no blow is on its way
            return input;
        });
    };
    // What a script changes after a step the clients only hear of with the next one, so nobody is healed then.
    const auto checkAgreement = [&] {
        heals = false;
        session.checkAgreement();
        heals = true;
    };
    join({"Ann", "Bob"});
    join({"Cy"});
    ride(35);
    join({"Dee"});
    ride(25);
    checkAgreement();
    session.host().world().request = RaceRequest{baseId(TRACK_BAYSIDE)};
    ride(35);
    const int busted = countOf(session.events(), RideEventKind::BUSTED);
    s_busted_online += busted;
    check(races == 2 && most >= 2, std::format("two races, at most {} police out, {} came, {} busted, {} shouts", most, countOf(session.events(), RideEventKind::COP_COMES), busted,
                                               countOf(session.events(), RideEventKind::COP_SHOUT)));
    expect(mode != GameMode::COP || countOf(session.events(), RideEventKind::COP_SHOUT) > 0, "players who are the police shout");
    expect(begins_afresh, "none is left from the race before");
    expect(are_police, mode == GameMode::COP ? "all players are the police, also who came late" : "and no player is the police");
    checkAgreement();
}

// In Cop mode a player whose bike breaks is out, and the others ride on until nobody is left.
void testBrokenOnline(const Content& content, const WorldMap& map, BadNetworkSettings network) {
    std::puts("Online, Cop mode, the players' bikes break one after the other");
    auto plan = std::make_shared<ScriptPlan>();
    int to_break = -1;  // the player's number, once
    std::vector<RiderId> players;
    plan->on_step = [&](World& world) {
        players.clear();
        for (auto [id, rider] : world.riders) {
            if (rider.player != 0) {
                players.push_back(id);
            }
            if (!rider.is_out && rider.machine.health > 0) {
                rider.machine.health = rider.machine.max_health;
            }
        }
        if (to_break >= 0) {
            std::vector<RideEvent> events;
            Ride ride(world, map, makeStepLength(1.0f / RATE), events);
            Rider& rider = *world.riders.find(players[static_cast<std::size_t>(to_break)]);
            rider.machine.health = -1;
            RR_bikeCrash(ride, rider.machine);
            to_break = -1;
        }
    };
    HostSettings settings = raceSettings(4, baseId(TRACK_BAYSIDE));
    settings.content = content;
    settings.map = &map;
    settings.race.rules.mode = GameMode::COP;
    settings.race.rules.level = RaceLevel::COP;
    settings.make_scripts = makeTestScripts(plan);
    Session session(std::move(settings), network);
    for (const char* const name : {"Ann", "Bob"}) {
        JoinSettings join;
        join.names = {name};
        join.bike = content.bikes[0].id;
        join.network = network;
        session.join(std::move(join));
        session.idle(3);
    }
    const auto ride = [&](double seconds) {
        session.run(seconds, [](TestClient& test_client, std::size_t player) {
            const Rider* const own = test_client.rider(player);
            return own != nullptr && own->is_active && !own->is_out ? roadInput(test_client.client->world(), *own, 1.5f) : RiderInput{};
        });
    };
    // What the host and every client say of that player.
    const auto isOut = [&](std::size_t number) {
        const Rider* const at_host = session.host().world().riders.find(players[number]);
        bool is_out = at_host != nullptr && at_host->is_out;
        for (const auto& test_client : session.clients()) {
            const Rider* const seen = test_client->client->world().riders.find(players[number]);
            is_out = is_out && seen != nullptr && seen->is_out;
        }
        return is_out;
    };
    ride(12);
    expect(players.size() == 2, "two are the police");
    to_break = 1;
    ride(9);
    const World& world = session.host().world();
    expect(isOut(1) && !isOut(0), "one is out, on every PC");
    expect(!world.race.is_over && world.race.phase == RacePhase::RACING, "and the race goes on");
    const float before = distOf(world, players[0]);
    ride(3);
    check(distOf(world, players[0]) > before + 20, std::format("the other rides on, {:.0f} m in 3 s", distOf(world, players[0]) - before));
    session.checkAgreement();
    to_break = 0;
    ride(18);
    expect(isOut(0) && world.race.phase == RacePhase::OVER, "with the last bike the race is over");
    bool all_know = true;
    for (const auto& test_client : session.clients()) {
        all_know = all_know && test_client->client->world().race.phase == RacePhase::OVER;
    }
    expect(all_know, "for everybody");
}

}  // namespace

int main(int argument_count, char** arguments) {
    startTests(argument_count, arguments);
    if (std::string(TEST_ROM).empty()) {
        std::puts("skipped: no ROM");
        return finishTest("police_test");
    }
    const std::optional<Assets> assets = loadAssets(readWholeFile(TEST_ROM));
    expect(assets.has_value(), "the ROM gives its assets");
    if (assets) {
        const Content content = raceContent(*assets);
        const WorldMap& map = assets->world;
        testComing(content, map);
        testCalls(content, map);
        testGivingUp(content, map);
        testBusts(content, map);
        testBustedAmongOthers(content, map);
        testGames(content, map);
        testLeader(content, map);
        testCalledEarly(content, map);
        testCopMode(content, map);
        testCopModeEnds(content, map);
        testNoCatchingUp(content, map);
        testLaterRounds(content, map);
        testMany(content, map);
        testAllTracks(content, map);
        testSaved(content, map);
        testHostileRules(content, map);
        testOnline(content, map, "Online, racing, no lag", GameMode::THRASH, GOOD_NETWORK);
        testOnline(content, map, "Online, racing, 100 ms each way +-30 ms, 10% lost, 5% twice, 5% out of order", GameMode::THRASH, WORSE_NETWORK);
        testOnline(content, map, "Online, Cop mode, 50 ms each way +-10 ms, 5% lost", GameMode::COP, FAR_NETWORK);
        expect(s_busted_online > 0, "somebody was busted online");
        testBrokenOnline(content, map, FAR_NETWORK);
    }
    return finishTest("police_test");
}
