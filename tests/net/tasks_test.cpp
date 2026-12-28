// The ready-made tasks for the computer's riders (RideTask) in real races on the original's tracks: turning round, riding against the
// race, chasing, following, stopping and so on. And does a race that was sent to another PC in the middle of it go on the same?
// Needs the player's ROM.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <format>
#include <functional>
#include <map>
#include <mutex>
#include <numeric>
#include <string>
#include <thread>
#include <vector>

#include "../assets/read_file.hpp"
#include "../check_test.hpp"
#include "assets/asset_names.hpp"
#include "assets/assets.hpp"
#include "game/core/numbers.hpp"
#include "game/race/race.hpp"
#include "game/race/race_content.hpp"
#include "game/race/race_step.hpp"
#include "game/race/racer_info.hpp"
#include "game/race/rules.hpp"
#include "game/riders/orders.hpp"
#include "game/riders/pick.hpp"
#include "game/riders/way.hpp"
#include "net/world_parts.hpp"

namespace {

constexpr int RATE = 25;
constexpr unsigned THREADS = 6;

struct Setting {
    TextId track;
    int riders = 13;
    float vehicles_per_km = 0;
    float people_per_km = 0;
    RaceLevel level = RaceLevel::LEVEL_3;
    std::uint32_t seed = 1;
    int rate = RATE;
};

const WorldMap* s_map = nullptr;

void check(bool is_right, const std::string& what) { expect(is_right, what.c_str()); }

World beginRace(const Content& content, const Setting& setting) {
    World world;
    world.content = content;
    world.random.seed = setting.seed;
    world.rules.level = setting.level;
    world.rules.steps_per_second = setting.rate;
    world.rules.computer_riders.count = setting.riders;
    world.rules.vehicles_per_km = setting.vehicles_per_km;
    world.rules.people_per_km = setting.people_per_km;
    const TrackPath& path = *content.tracks.find(setting.track)->path;
    world.rules.mode = path.start != 0 ? GameMode::THREE_LAPS : GameMode::THRASH;
    startRace(world, setting.track, {});
    addComputerRiders(world);
    return world;
}

using EachStep = std::function<void(World&, const std::vector<RideEvent>&)>;
void ride(World& world, float seconds, const EachStep& after = {}) {
    std::vector<RideEvent> events;
    const std::vector<RiderInput> inputs(world.riders.slotCount());
    const int steps = static_cast<int>(seconds * static_cast<float>(world.rules.steps_per_second));
    for (int i = 0; i < steps; i++) {
        events.clear();
        stepRace(world, *s_map, inputs, events);
        if (after) {
            after(world, events);
        }
    }
}

void eachAtOnce(std::size_t count, const std::function<void(std::size_t)>& run) {
    std::atomic<std::size_t> next = 0;
    std::vector<std::jthread> threads;
    for (unsigned i = 0; i < THREADS; i++) {
        threads.emplace_back([&] {
            for (std::size_t number = next++; number < count; number = next++) {
                run(number);
            }
        });
    }
}

const TrackPath& pathOf(const World& world) { return *world.content.tracks.find(world.track)->path; }

// How far his bike looks along the race: 1, or -1 against it.
float looksAlong(const World& world, const Rider& rider) {
    const Vec2f along = RR_bezier2Tangent(pathOf(world).nodeCurve(rider.info.node), RR_clampF(rider.info.t, 0, 1));
    return RR_vec2Dot(along, RR_vec3ToVec2(rider.machine.forward_axis));
}
bool isBesideRoad(const World& world, const Rider& rider) {
    const PathNode& node = pathOf(world).nodes[static_cast<std::size_t>(rider.path.node)];
    return rider.path.road_offset < -roadWidth(node.left_width) - innerShoulder(node.left_shoulder) - 1 ||
           rider.path.road_offset > roadWidth(node.right_width) + innerShoulder(node.right_shoulder) + 1;
}

struct Counts {
    int riders = 0;
    int turned = 0;
    float turn_seconds = 0, longest_turn = 0;
    float metres = 0, seconds = 0;  // ridden after the turn, along the road
    int crashes = 0;
    int put_back = 0;
    int vehicle_hits = 0;
    float beside_road = 0;  // seconds
    float on_right = 0;
};

// All of them turn round at once, and ride back for a minute. Or they just ride on, to compare.
Counts rideBack(const Content& content, const Setting& setting, bool is_turning) {
    World world = beginRace(content, setting);
    ride(world, 45);
    Counts counts;
    std::map<std::uint32_t, float> turned_at, dist;
    float clock = 0;
    if (is_turning) {
        for (auto [id, rider] : world.riders) {
            giveTask(world, rider, RideTask::TURN_ROUND);
        }
    }
    counts.riders = static_cast<int>(world.riders.size());
    ride(world, 90, [&](World& now, const std::vector<RideEvent>& events) {
        const float step = now.rules.stepSeconds();
        clock += step;
        for (const RideEvent& event : events) {
            counts.crashes += event.kind == RideEventKind::CRASH ? 1 : 0;
            counts.put_back += event.kind == RideEventKind::PUT_BACK ? 1 : 0;
            const Rider* const rider = now.riders.find(event.rider);
            // Somebody who lies on a car hits it in every step.
            counts.vehicle_hits += event.kind == RideEventKind::HIT_VEHICLE && rider != nullptr && !rider->machine.tumbling ? 1 : 0;
        }
        for (const auto [id, rider] : now.riders) {
            const float at = trackPosOf(now, rider).dist;
            const bool looks_right = is_turning ? looksAlong(now, rider) < -0.7f : true;
            if (!turned_at.contains(id.index) && looks_right && !rider.machine.tumbling) {
                turned_at[id.index] = clock;
                dist[id.index] = at;
                counts.turned++;
                counts.turn_seconds += clock;
                counts.longest_turn = std::max(counts.longest_turn, clock);
            }
            if (turned_at.contains(id.index) && clock - turned_at[id.index] < 60 && rider.info.racing && (is_turning ? at > 20 : true)) {
                counts.metres += std::fabs(at - dist[id.index]);
                dist[id.index] = at;
                counts.seconds += step;
                counts.beside_road += isBesideRoad(now, rider) ? step : 0;
                counts.on_right += (rider.path.road_offset > 0) != is_turning ? step : 0;
            }
        }
    });
    return counts;
}

std::string describe(const Counts& counts) {
    return std::format("{:2} of {:2} turned, in {:4.1f} s on average, {:4.1f} at most; then {:4.1f} m/s, {:3} crashes, {:3} put back, {:3} vehicle hits, {:4.1f}% beside the road, {:4.1f}% on the right", counts.turned,
                       counts.riders, counts.turn_seconds / static_cast<float>(std::max(counts.turned, 1)), counts.longest_turn, counts.metres / std::max(counts.seconds, 1.0f), counts.crashes, counts.put_back,
                       counts.vehicle_hits, 100 * counts.beside_road / std::max(counts.seconds, 1.0f), 100 * counts.on_right / std::max(counts.seconds, 1.0f));
}


// A few of each kind: towns, country roads, circuits.
const TextId SOME_TRACKS[] = {baseId(TRACK_BAYSIDE), baseId(TRACK_EASY_RIDER), baseId(TRACK_WRONG_WAY), baseId(TRACK_BUMPS_N_JUMPS), baseId(TRACK_COASTAL_TOUR),
                              baseId(TRACK_RUSH_HOUR), baseId(TRACK_WHINE_COUNTRY), baseId(TRACK_FIGURE_EIGHT), baseId(TRACK_THE_EDGE), baseId(TRACK_TWISTYLAND)};

void add(Counts& all, const Counts& one) {
    all.riders += one.riders;
    all.turned += one.turned;
    all.turn_seconds += one.turn_seconds;
    all.longest_turn = std::max(all.longest_turn, one.longest_turn);
    all.metres += one.metres;
    all.seconds += one.seconds;
    all.crashes += one.crashes;
    all.put_back += one.put_back;
    all.vehicle_hits += one.vehicle_hits;
    all.beside_road += one.beside_road;
    all.on_right += one.on_right;
}

void testRidingBack(const Content& content) {
    std::vector<TextId> tracks;
    for (const auto& [id, kind] : content.tracks) {
        tracks.push_back(id);
    }
    std::vector<Counts> back(tracks.size()), ahead(tracks.size());
    eachAtOnce(tracks.size(), [&](std::size_t i) {
        const Setting setting = {.track = tracks[i], .vehicles_per_km = 3};
        back[i] = rideBack(content, setting, true);
        ahead[i] = rideBack(content, setting, false);
    });
    Counts all, others;
    for (std::size_t i = 0; i < tracks.size(); i++) {
        if (back[i].turned == 0) {
            continue;  // so short that the race was over before
        }
        std::printf("      %-32s %s\n", std::string(tracks[i].text()).c_str(), describe(back[i]).c_str());
        add(all, back[i]);
        add(others, ahead[i]);
    }
    std::printf("      all:     %s\n      forward: %s\n", describe(all).c_str(), describe(others).c_str());
    check(all.turned >= all.riders * 98 / 100 && all.longest_turn < 65, std::format("{} of {} riders turn round among traffic", all.turned, all.riders));
    check(all.metres / all.seconds > 35 && all.crashes <= others.crashes, "and ride back for a minute, fast and with no more crashes than those who race");
    check(all.beside_road < 0.03f * all.seconds && all.on_right > 0.85f * all.seconds, "on their right side of the road");
}

// --- Tasks with an aim ---

RiderId placed(const World& world, std::size_t place) { return world.race.order[std::min(place, world.race.order.size() - 1)].rider; }
float gapOf(const World& world, const Rider& rider, const Rider& aim) { return trackPosOf(world, aim).dist - trackPosOf(world, rider).dist; }
Aim at(RiderId id) {
    Aim aim;
    aim.kind = AimKind::RIDER;
    aim.rider = id;
    return aim;
}
Aim at(const Vec3f& place) {
    Aim aim;
    aim.kind = AimKind::PLACE;
    aim.place = place;
    return aim;
}

constexpr float NEVER = 1e9f;
// Until it is done; NEVER if that takes longer.
float secondsUntil(World& world, float longest, const std::function<bool(const World&)>& is_done) {
    float found = NEVER;
    for (float seconds = 0; seconds < longest && found == NEVER; seconds += world.rules.stepSeconds()) {
        ride(world, world.rules.stepSeconds() * 1.01f);
        found = is_done(world) ? seconds : NEVER;
    }
    return found;
}

// Nobody gets to the finish so, and the race goes on: the others are only traffic.
void calmDown(World& world) {
    for (auto [id, rider] : world.riders) {
        if (!rider.info.is_cop) {
            giveTask(world, rider, RideTask::PATROL);
            rider.orders.task_state.speed = 30;
        }
    }
}

// On each track, with several seeds. `run` gives a number for each, and `is_good` says whether it is one.
void onTracks(const Content& content, const char* what, float share, const std::function<bool(float)>& is_good, const std::function<float(World&)>& run, float vehicles = 2,
              float people = 0) {
    constexpr std::size_t SEEDS = 4;
    constexpr std::size_t COUNT = std::size(SOME_TRACKS) * SEEDS;
    std::vector<float> results(COUNT);
    eachAtOnce(COUNT, [&](std::size_t i) {
        World world = beginRace(content, {.track = SOME_TRACKS[i / SEEDS], .vehicles_per_km = vehicles, .people_per_km = people, .seed = static_cast<std::uint32_t>(i % SEEDS + 1)});
        ride(world, 20);
        calmDown(world);
        results[i] = run(world);
    });
    const auto good = static_cast<std::size_t>(std::ranges::count_if(results, is_good));
    std::vector<float> sorted = results;
    std::ranges::sort(sorted);
    const auto text = [](float number) { return number >= NEVER ? std::string("never") : std::format("{:.1f}", number); };
    check(static_cast<float>(good) >= share * static_cast<float>(COUNT),
          std::format("{}: {} of {}, half of them up to {}, the last {}", what, good, COUNT, text(sorted[COUNT / 2]), text(sorted.back())));
    for (std::size_t i = 0; i < COUNT; i++) {
        if (!is_good(results[i])) {
            std::printf("        not on %s, seed %zu: %s\n", std::string(SOME_TRACKS[i / SEEDS].text()).c_str(), i % SEEDS + 1, text(results[i]).c_str());
        }
    }
}

bool isInTime(float seconds) { return seconds < NEVER; }
bool isTrue(float value) { return value > 0; }
bool isDone(const World& world, RiderId id) { return world.riders.find(id)->orders.task_state.is_done; }

void testChase(const Content& content) {
    const auto chase = [](World& world, RiderId who, RiderId whom) {
        giveTask(world, *world.riders.find(who), RideTask::CHASE, at(whom));
        return secondsUntil(world, 120, [&](const World& now) { return isDone(now, who); });
    };
    onTracks(content, "the last one catches the leader, who rides at 40 m/s; seconds", 0.9f, isInTime, [&](World& world) {
        const RiderId leader = placed(world, 0);
        world.riders.find(leader)->orders.speed = 40;
        return chase(world, placed(world, 100), leader);
    });
    // All bikes are about as fast. Who starts far behind, or falls on the way, isn't there before the race is over.
    onTracks(content, "the last one catches one who races, a few places ahead; seconds", 0.7f, isInTime, [&](World& world) {
        const RiderId aim = placed(world, 9);
        giveTask(world, *world.riders.find(aim), RideTask::NONE);
        return chase(world, placed(world, 100), aim);
    });
    onTracks(content, "the leader turns round for one who stands behind them; seconds", 0.9f, isInTime, [&](World& world) {
        const RiderId last = placed(world, 100);
        giveTask(world, *world.riders.find(last), RideTask::STOP);
        ride(world, 15);
        return chase(world, placed(world, 0), last);
    });
    onTracks(content, "and waits for one who comes from behind; seconds", 0.9f, isInTime, [&](World& world) { return chase(world, placed(world, 0), placed(world, 100)); });
    onTracks(content, "one who rides back is met and caught as well; seconds", 0.9f, isInTime, [&](World& world) {
        const RiderId leader = placed(world, 0);
        Rider& aim = *world.riders.find(leader);
        aim.orders.speed = 30;
        giveTask(world, aim, RideTask::PATROL, {}, 0, true);
        return chase(world, placed(world, 100), leader);
    });
    // Whom they reach they hit.
    onTracks(content, "blows at the one that they chase, in 60 s", 0.7f, isTrue, [&](World& world) {
        const RiderId aim = placed(world, 5), who = placed(world, 7);
        world.riders.find(aim)->orders.speed = 40;
        giveTask(world, *world.riders.find(aim), RideTask::PATROL);
        giveTask(world, *world.riders.find(who), RideTask::CHASE, at(aim));
        float blows = 0;
        ride(world, 60, [&](World&, const std::vector<RideEvent>& events) {
            blows += static_cast<float>(std::ranges::count_if(events, [&](const RideEvent& event) { return event.kind == RideEventKind::BLOW && event.other == who && event.rider == aim; }));
        });
        return blows;
    });
}

void testFollow(const Content& content) {
    for (const bool is_backward : {false, true}) {
        onTracks(content, is_backward ? "following 20 m behind one who rides back: share of a minute within 8 m of that" : "following 20 m behind a rider: share of a minute within 8 m of that", 0.9f,
                 [](float share) { return share > 0.7f; }, [&](World& world) {
                     const RiderId first = placed(world, 4), second = placed(world, 5);
                     Rider& ahead = *world.riders.find(first);
                     ahead.orders.speed = 30;
                     giveTask(world, ahead, RideTask::PATROL, {}, 0, is_backward);
                     giveTask(world, *world.riders.find(second), RideTask::FOLLOW, at(first), 20);
                     ride(world, 45);
                     int steps = 0, near = 0;
                     ride(world, 60, [&](World& now, const std::vector<RideEvent>&) {
                         const float gap = wayBetween(pathOf(now), placeOf(*now.riders.find(second)), placeOf(*now.riders.find(first))) * (is_backward ? -1.0f : 1.0f);
                         steps++;
                         near += std::fabs(gap - 20) < 8 ? 1 : 0;
                     });
                     return static_cast<float>(near) / static_cast<float>(steps);
                 });
    }
}

// Who waits for them at 30 m/s until then first has to catch up, and in the bends the gap changes with their speed.
void testFollowRacer(const Content& content) {
    onTracks(content, "following 20 m behind one who races: share of a minute within 10 m of that", 0.2f, [](float share) { return share > 0.7f; }, [&](World& world) {
        const RiderId first = placed(world, 4), second = placed(world, 5);
        giveTask(world, *world.riders.find(first), RideTask::NONE);
        giveTask(world, *world.riders.find(second), RideTask::FOLLOW, at(first), 20);
        ride(world, 30);
        int steps = 0, near = 0;
        ride(world, 60, [&](World& now, const std::vector<RideEvent>&) {
            steps++;
            near += std::fabs(wayBetween(pathOf(now), placeOf(*now.riders.find(second)), placeOf(*now.riders.find(first))) - 20) < 10 ? 1 : 0;
        });
        return static_cast<float>(near) / static_cast<float>(steps);
    });
}

void testOvertakeAndFlee(const Content& content) {
    onTracks(content, "overtaking one who races; seconds", 0.45f, isInTime, [](World& world) {
        const RiderId aim = placed(world, 3), who = placed(world, 8);
        giveTask(world, *world.riders.find(aim), RideTask::NONE);
        giveTask(world, *world.riders.find(who), RideTask::OVERTAKE, at(aim), 15);
        return secondsUntil(world, 90, [&](const World& now) { return isDone(now, who); });
    });
    onTracks(content, "overtaking a rider at 40 m/s; seconds", 0.9f, isInTime, [](World& world) {
        const RiderId aim = placed(world, 3), who = placed(world, 8);
        world.riders.find(aim)->orders.speed = 40;
        giveTask(world, *world.riders.find(aim), RideTask::PATROL);
        giveTask(world, *world.riders.find(who), RideTask::OVERTAKE, at(aim), 15);
        return secondsUntil(world, 90, [&](const World& now) { return isDone(now, who) && gapOf(now, *now.riders.find(who), *now.riders.find(aim)) < -14; });
    });
    onTracks(content, "fleeing 300 m back from one who stands ahead; seconds", 0.9f, isInTime, [](World& world) {
        const RiderId aim = placed(world, 3), who = placed(world, 9);
        giveTask(world, *world.riders.find(aim), RideTask::STOP);
        giveTask(world, *world.riders.find(who), RideTask::FLEE, at(aim), 300);
        return secondsUntil(world, 90, [&](const World& now) { return isDone(now, who); });
    });
}

void testOthers(const Content& content) {
    std::atomic<int> cars = 0;
    onTracks(content, "following a car, 15 m behind its middle: share of a minute within 8 m of that", 0.7f, [](float share) { return share > 0.6f; }, [&](World& world) {
        const RiderId who = placed(world, 5);
        Rider& rider = *world.riders.find(who);
        // The next one that goes the same way.
        Aim aim;
        float nearest = 1000;
        for (const auto [id, vehicle] : world.vehicles) {
            const WayPlace there = nearestPlace(pathOf(world), RR_vec3ToVec2(vehicle.body.pos));
            const float gap = wayBetween(pathOf(world), placeOf(rider), there);
            const Vec2f along = RR_bezier2Tangent(pathOf(world).nodeCurve(there.node), there.t);
            if (vehicle.is_driving && gap > 0 && gap < nearest && RR_vec2Dot(along, RR_vec3ToVec2(vehicle.body.vel)) > 5) {
                nearest = gap;
                aim.kind = AimKind::VEHICLE;
                aim.vehicle = id;
            }
        }
        if (aim.kind == AimKind::NOTHING) {
            return 1.0f;  // no car, no test
        }
        cars++;
        giveTask(world, rider, RideTask::FOLLOW, aim);
        ride(world, 25);
        int steps = 0, near = 0;
        ride(world, 60, [&](World& now, const std::vector<RideEvent>&) {
            if (rider.orders.task != RideTask::FOLLOW) {
                return;  // it has left the road
            }
            const WayPlace there = nearestPlace(pathOf(now), RR_vec3ToVec2(now.vehicles.find(aim.vehicle)->body.pos));
            steps++;
            near += std::fabs(wayBetween(pathOf(now), placeOf(rider), there) - 15) < 8 ? 1 : 0;
        });
        return steps > 0 ? static_cast<float>(near) / static_cast<float>(steps) : 1.0f;
    }, 6);
    onTracks(content, "somebody on foot is run over by the one who chases them, who then races again; seconds", 0.7f, isInTime, [&](World& world) {
        const RiderId who = placed(world, 0);
        Rider& rider = *world.riders.find(who);
        // The next one ahead who isn't reached at once.
        Aim aim;
        aim.kind = AimKind::PERSON;
        float nearest = 1000;
        for (const auto [id, person] : world.people) {
            const float gap = wayBetween(pathOf(world), placeOf(rider), nearestPlace(pathOf(world), RR_vec3ToVec2(person.body.pos)));
            if (person.isUpright() && gap > 60 && gap < nearest) {
                nearest = gap;
                aim.person = id;
            }
        }
        if (nearest == 1000) {
            return NEVER;
        }
        giveTask(world, rider, RideTask::CHASE, aim);
        float seconds = 0, found = NEVER;
        ride(world, 60, [&](World& now, const std::vector<RideEvent>& events) {
            seconds += now.rules.stepSeconds();
            for (const RideEvent& event : events) {
                if (event.kind == RideEventKind::PERSON_RUN_OVER && event.person == aim.person && event.rider == who && found == NEVER) {
                    found = seconds;
                }
            }
        });
        return rider.orders.task == RideTask::NONE ? found : NEVER;
    }, 0, 20);
    check(cars > 25, std::format("there was a car for {} of them", cars.load()));
}

// --- Places ---

void testGoTo(const Content& content) {
    const auto goTo = [](World& world, float metres, float offset, float near) {
        const RiderId who = placed(world, 6);
        Rider& rider = *world.riders.find(who);
        const TrackPath& path = pathOf(world);
        const WayPlace there = placeFrom(path, placeOf(rider), metres);
        const Vec2f middle = middleAt(path, there), to_left = RR_bezier2Normal(path.nodeCurve(there.node), there.t);
        const Vec3f place = {middle.x - to_left.x * offset, middle.y - to_left.y * offset, 0};
        giveTask(world, rider, RideTask::GO_TO, at(place));
        const float seconds = secondsUntil(world, 90, [&](const World& now) { return isDone(now, who); });
        ride(world, 10);
        const bool stays = rider.machine.body.speed < 0.5f && RR_vec2Distance(RR_vec3ToVec2(rider.machine.body.pos), RR_vec3ToVec2(place)) < near;
        return stays ? seconds : NEVER;
    };
    // Without cars: they don't brake for anybody who stands on the road.
    onTracks(content, "going to a place on the road 600 m ahead, and staying within 5 m; seconds", 0.9f, isInTime, [&](World& world) { return goTo(world, 600, 2, 5); }, 0);
    onTracks(content, "to one 300 m behind; seconds", 0.9f, isInTime, [&](World& world) { return goTo(world, -300, 2, 5); }, 0);
    // Houses, fences or water may be in between, so not everywhere to the place itself.
    onTracks(content, "to one 25 m beside the road, 400 m ahead; seconds", 0.3f, isInTime, [&](World& world) { return goTo(world, 400, 25, 5); }, 0);
    onTracks(content, "the same, or at least as near as the road goes; seconds", 0.85f, isInTime, [&](World& world) { return goTo(world, 400, 25, 32); }, 0);
}

void testStop(const Content& content) {
    int riders = 0, stopped = 0, stayed = 0, went_on = 0, at_edge = 0, on_junction = 0;
    int crashes = 0, put_back = 0;
    float slowest = 0;
    std::vector<World> worlds;
    for (const TextId& track : SOME_TRACKS) {
        worlds.push_back(beginRace(content, {.track = track, .vehicles_per_km = 2}));
    }
    std::mutex mutex;
    eachAtOnce(worlds.size(), [&](std::size_t i) {
        World& world = worlds[i];
        ride(world, 25);
        for (auto [id, rider] : world.riders) {
            giveTask(world, rider, RideTask::STOP);
        }
        std::map<std::uint32_t, float> stopped_at;
        std::map<std::uint32_t, Vec3f> places;
        float clock = 0;
        ride(world, 40, [&](World& now, const std::vector<RideEvent>&) {
            clock += now.rules.stepSeconds();
            for (const auto [id, rider] : now.riders) {
                if (rider.orders.task_state.is_done && !stopped_at.contains(id.index)) {
                    stopped_at[id.index] = clock;
                }
            }
        });
        for (const auto [id, rider] : world.riders) {
            places[id.index] = rider.machine.body.pos;
        }
        int now_crashes = 0, now_put_back = 0;
        ride(world, 60, [&](World&, const std::vector<RideEvent>& events) {
            now_crashes += static_cast<int>(std::ranges::count(events, RideEventKind::CRASH, &RideEvent::kind));
            now_put_back += static_cast<int>(std::ranges::count(events, RideEventKind::PUT_BACK, &RideEvent::kind));
        });
        const std::scoped_lock lock(mutex);
        crashes += now_crashes;
        put_back += now_put_back;
        for (auto [id, rider] : world.riders) {
            riders++;
            stopped += stopped_at.contains(id.index) ? 1 : 0;
            slowest = std::max(slowest, stopped_at.contains(id.index) ? stopped_at[id.index] : 0);
            stayed += RR_vec3Distance(places[id.index], rider.machine.body.pos) < 0.5f && !rider.machine.tumbling ? 1 : 0;
            const PathNode& node = pathOf(world).nodes[static_cast<std::size_t>(rider.path.node)];
            at_edge += rider.path.road_offset > roadWidth(node.right_width) * 0.5f ? 1 : 0;
            on_junction += node.type != RoadNodeType::POINT && (&node)[2].type != RoadNodeType::POINT ? 1 : 0;
            giveTask(world, rider, RideTask::NONE);
        }
        ride(world, 15);
        for (const auto [id, rider] : world.riders) {
            went_on += rider.machine.body.speed > 25 && !rider.orders.task_state.has_own_way ? 1 : 0;
        }
    });
    check(stopped >= riders * 98 / 100 && slowest < 35, std::format("{} of {} riders stop, the last after {:.1f} s", stopped, riders, slowest));
    check(stayed >= riders * 98 / 100 && crashes <= 2 && put_back <= 2, std::format("{} stand still for a minute; {} crash, {} are put back", stayed, crashes, put_back));
    check(at_edge >= riders * 9 / 10, std::format("{} of them on the outer half of the right side or beside the road, {} on a junction", at_edge, on_junction));
    check(went_on >= riders * 9 / 10, std::format("{} ride faster than 25 m/s in the race again 15 s later", went_on));
}

// --- The race itself ---

// After a turn back and another one they have to get the laps and metres that they really rode.
void testStandings(const Content& content) {
    onTracks(content, "back over 40 s and then on: the largest jump of anybody's place in the race in one step, in metres", 0.95f, [](float jump) { return jump < 12; },
             [](World& world) {
                 // Until the first moment back in the race all changes have to be what a bike can ride in a step.
                 std::map<std::uint32_t, float> before;
                 for (auto [id, rider] : world.riders) {
                     giveTask(world, rider, RideTask::PATROL, {}, 0, true);
                     rider.orders.speed = 40;
                 }
                 float largest = 0;
                 const EachStep look = [&](World& now, const std::vector<RideEvent>& events) {
                     for (const auto [id, rider] : now.riders) {
                         const float dist = trackPosOf(now, rider).dist;
                         const bool was_put_back = std::ranges::any_of(events, [&](const RideEvent& event) { return event.kind == RideEventKind::PUT_BACK && event.rider == id; });
                         if (before.contains(id.index) && !was_put_back && !rider.machine.tumbling && rider.path.off_since < 0 && rider.orders.task_state.has_own_way) {
                             largest = std::max(largest, std::fabs(dist - before[id.index]));
                         }
                         before[id.index] = dist;
                     }
                 };
                 ride(world, 40, look);
                 for (auto [id, rider] : world.riders) {
                     giveTask(world, rider, RideTask::NONE);
                 }
                 ride(world, 40, look);
                 return largest;
             });
}

// On a track that isn't a circuit the way back ends at its start.
void testStartOfTrack(const Content& content) {
    onTracks(content, "riding back to the start: how many stand there, of 13", 0.9f, [](float count) { return count >= 12; }, [](World& world) {
        if (pathOf(world).start != 0) {
            return 13.0f;  // there the way goes on
        }
        for (auto [id, rider] : world.riders) {
            giveTask(world, rider, RideTask::PATROL, {}, 0, true);
            rider.orders.task_state.speed = 40;
        }
        ride(world, 120);
        float count = 0;
        for (const auto [id, rider] : world.riders) {
            count += trackPosOf(world, rider).dist < 150 && rider.machine.body.speed < 0.5f && !rider.machine.tumbling ? 1 : 0;
        }
        return count;
    });
}

// What it costs: all of very many riders at once with a task, or without.
void testTime(const Content& content) {
    const auto milliseconds = [&](bool has_tasks) {
        World world = beginRace(content, {.track = SOME_TRACKS[0], .riders = 150, .vehicles_per_km = 2});
        ride(world, 15);
        if (has_tasks) {
            for (auto [id, rider] : world.riders) {
                giveTask(world, rider, RideTask::PATROL, {}, 0, id.index % 2 == 0);
            }
        }
        const auto start = std::chrono::steady_clock::now();
        ride(world, 20);
        return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() / (20 * RATE);
    };
    const double without = milliseconds(false), with = milliseconds(true);
    std::printf("      150 riders: %.2f ms a step in the race, %.2f ms with tasks\n", without, with);
}

// The first curve of a circuit has two numbers: the way over the start is as short as any other, whichever somebody has.
void testWayOverStart(const Content& content) {
    constexpr float ROUGH = 5;  // metres that a place on a long curve may be off
    int circuits = 0, wrong = 0;
    for (const auto& [id, kind] : content.tracks) {
        const TrackPath& path = *kind.path;
        if (path.start == 0) {
            continue;
        }
        circuits++;
        for (const int first : {0, path.start}) {
            for (float from = -60; from <= 60; from += 10) {
                for (float to = -60; to <= 60; to += 10) {
                    const WayPlace a = placeFrom(path, {first, 0}, from);
                    const WayPlace b = nearestPlace(path, middleAt(path, placeFrom(path, {0, 0}, to)));
                    wrong += std::fabs(wayBetween(path, a, b) - (to - from)) > ROUGH || std::fabs(wayBetween(path, b, a) - (from - to)) > ROUGH ? 1 : 0;
                }
            }
        }
    }
    check(circuits > 0 && wrong == 0, std::format("the way over the start of {} circuits: {} are wrong", circuits, wrong));
}

// Whoever chases somebody turns round for them, also if a script says so anew in each step; and a player who gets their bike back has no task.
void testGivenAgain(const Content& content) {
    onTracks(content, "chasing one who stands behind, told so in every step; seconds", 0.9f, isInTime, [](World& world) {
        const RiderId last = placed(world, 100), first = placed(world, 0);
        giveTask(world, *world.riders.find(last), RideTask::STOP);
        ride(world, 15);
        return secondsUntil(world, 120, [&](const World& now) {
            const bool is_there = isDone(now, first);
            giveTask(world, *world.riders.find(first), RideTask::CHASE, at(last));
            return is_there;
        });
    });
    World world = beginRace(content, {.track = SOME_TRACKS[0]});
    ride(world, 10);
    Rider& rider = *world.riders.find(placed(world, 3));
    giveTask(world, rider, RideTask::PATROL, {}, 0, true);
    ride(world, 20);
    const bool was_backward = ridesBackward(rider.orders);
    rider.control = RiderControl::PLAYER;
    ride(world, 0.2f);
    check(was_backward && !hasOwnWay(rider.orders), "a player who rides again for himself has no task");
}

// Where every round counts a point, those that they rode back and then forward again don't count twice.
void testRounds(const Content& content) {
    World world;
    world.content = content;
    world.rules.mode = GameMode::PED_HUNT;
    while (!modeRules(world).scores_laps) {
        world.rules.mode = static_cast<GameMode>(static_cast<int>(world.rules.mode) + 1);
    }
    world.rules.computer_riders.count = 13;
    startRace(world, baseId(TRACK_FIGURE_EIGHT), {});
    addComputerRiders(world);
    const float lap = pathOf(world).lap_length;
    const float first_round = pathOf(world).path_length;  // to the finish, which is a little further on than the start
    struct Ridden {
        float last = 0, now = 0, farthest = 0;
    };
    std::map<std::uint32_t, Ridden> ridden;
    std::map<std::uint32_t, int> downs;  // which count a point as well
    int back = 0;
    const EachStep count = [&](World& now, const std::vector<RideEvent>& events) {
        for (const RideEvent& event : events) {
            const bool is_down = event.kind == RideEventKind::KNOCKED_OUT || event.kind == RideEventKind::CRASH;
            downs[event.other.index] += is_down && event.other && event.other != event.rider ? 1 : 0;
        }
        for (const auto [id, rider] : now.riders) {
            Ridden& way = ridden[id.index];
            const float dist = trackPosOf(now, rider).dist;
            float moved = dist - way.last;
            moved -= std::round(moved / lap) * lap;
            way.last = dist;
            way.now += moved;
            way.farthest = std::max(way.farthest, way.now);
            back = std::max(back, rider.orders.task_state.rounds_back);
        }
    };
    const auto all = [&](RideTask task, bool is_backward) {
        for (auto [id, rider] : world.riders) {
            giveTask(world, rider, task, {}, 0, is_backward);
        }
    };
    ride(world, 30, count);
    all(RideTask::PATROL, true);
    ride(world, 90, count);
    for (auto [id, rider] : world.riders) {
        if (id.index % 2 == 0) {
            giveTask(world, rider, RideTask::NONE);
        } else {
            clearOrders(world, rider);
        }
    }
    ride(world, 150, count);
    int wrong = 0, rounds = 0;
    for (const auto [id, rider] : world.riders) {
        const int expected = static_cast<int>(std::floor((ridden[id.index].farthest - first_round) / lap)) + 1;
        wrong += static_cast<int>(rider.score) - downs[id.index] != expected ? 1 : 0;
        rounds += rider.score - downs[id.index];
    }
    check(wrong == 0 && back >= 1 && rounds > 0, std::format("{} points for rounds, though they rode up to {} back: {} riders have the wrong number", rounds, back, wrong));
}

// All tasks at once, some of them on the way back; and the race is made anew from its parts again and again.
void testRebuilding(const Content& content) {
    std::vector<int> differences(std::size(SOME_TRACKS));
    eachAtOnce(std::size(SOME_TRACKS), [&](std::size_t i) {
        World world = beginRace(content, {.track = SOME_TRACKS[i], .vehicles_per_km = 3, .rate = i % 2 == 0 ? 25 : 60});
        ride(world, 20);
        const std::vector<RiderInput> inputs(world.riders.slotCount());
        World copy;
        for (int step = 0; step < 60 * world.rules.steps_per_second; step++) {
            if (step % (15 * world.rules.steps_per_second) == 0) {
                int number = step / (15 * world.rules.steps_per_second);
                for (auto [id, rider] : world.riders) {
                    const auto task = static_cast<RideTask>(number++ % RIDE_TASK_COUNT);
                    const bool has_aim = task != RideTask::NONE && task != RideTask::TURN_ROUND && task != RideTask::STOP && task != RideTask::PATROL;
                    const RiderId other = placed(world, static_cast<std::size_t>(number * 5 % 13));
                    giveTask(world, rider, task, !has_aim ? Aim() : task == RideTask::GO_TO ? at(rider.machine.body.pos) : at(other == id ? placed(world, 0) == id ? placed(world, 1) : placed(world, 0) : other), 0,
                             number % 4 == 0);
                }
            }
            if (step % 97 == 50 || step % (15 * world.rules.steps_per_second) == 0) {
                copy = World();
                copy.content = world.content;
                bool is_taken = true;
                for (const auto& [key, part] : partsOf(world)) {
                    is_taken = is_taken && setPart(copy, key, part);
                }
                differences[i] += is_taken && isWhole(copy, *s_map) ? 0 : 1;
            }
            std::vector<RideEvent> events, same_events;
            stepRace(world, *s_map, inputs, events);
            stepRace(copy, *s_map, inputs, same_events);
            differences[i] += partsOf(world) != partsOf(copy) || events.size() != same_events.size() ? 1 : 0;
        }
    });
    const int all = std::accumulate(differences.begin(), differences.end(), 0);
    check(all == 0, std::format("made anew from its parts in the middle of all tasks, a race rides on in the same way: {} steps differ", all));
}

// Whoever rides back when all orders are taken from him turns round and races on.
void testClearing(const Content& content) {
    int riders = 0, races_on = 0, crashes = 0;
    for (const TextId& track : SOME_TRACKS) {
        World world = beginRace(content, {.track = track});
        ride(world, 45);
        for (auto [id, rider] : world.riders) {
            giveTask(world, rider, RideTask::PATROL, {}, 0, true);
        }
        ride(world, 25);
        std::vector<RiderId> back;
        for (auto [id, rider] : world.riders) {
            if (looksAlong(world, rider) < -0.8f && !rider.machine.tumbling) {
                clearOrders(world, rider);
                back.push_back(id);
            }
        }
        ride(world, 30, [&](World&, const std::vector<RideEvent>& events) { crashes += static_cast<int>(std::ranges::count(events, RideEventKind::CRASH, &RideEvent::kind)); });
        riders += static_cast<int>(back.size());
        races_on += static_cast<int>(std::ranges::count_if(back, [&](RiderId id) {
            const Rider& rider = *world.riders.find(id);
            return !hasOwnWay(rider.orders) && looksAlong(world, rider) > 0.5f;
        }));
    }
    check(riders > 50 && races_on > riders * 9 / 10, std::format("of {} who rode back when their orders were cleared {} race on 30 s later, after {} crashes", riders, races_on, crashes));
}

// The police that the computer rides don't race, so they have no place in it.
void testPolice(const Content& content) {
    const auto withPolice = [&](const TextId& track, std::uint32_t seed) {
        World world;
        world.content = content;
        world.random.seed = seed;
        world.rules.mode = GameMode::THRASH;
        world.rules.level = RaceLevel::LEVEL_2;
        world.rules.police.most_riders = 3;
        world.rules.police.per_km = 1;
        world.rules.computer_riders.count = 8;
        startRace(world, track, {});
        addComputerRiders(world);
        return world;
    };
    int turned = 0, stopped = 0, caught = 0, tried = 0;
    for (const TextId& track : SOME_TRACKS) {
        World world = withPolice(track, 1);
        ride(world, 12);
        calmDown(world);
        RiderId cop;
        secondsUntil(world, 100, [&](const World& now) {
            for (const auto [id, rider] : now.riders) {
                if (rider.info.is_cop && rider.is_active && rider.controls_filter == ControlsFilter::NONE && rider.machine.body.speed > 15) {
                    cop = id;
                }
            }
            return static_cast<bool>(cop);
        });
        if (!cop) {
            continue;
        }
        tried++;
        Rider& rider = *world.riders.find(cop);
        giveTask(world, rider, RideTask::TURN_ROUND);
        turned += secondsUntil(world, 40, [&](const World& now) { return looksAlong(now, *now.riders.find(cop)) < -0.8f && rider.machine.body.speed > 15; }) < NEVER ? 1 : 0;
        giveTask(world, rider, RideTask::STOP, {}, 0, true);
        stopped += secondsUntil(world, 30, [&](const World& now) { return isDone(now, cop); }) < NEVER ? 1 : 0;
        const auto last = std::ranges::find_if(world.race.order.rbegin(), world.race.order.rend(), [&](const TrackPos& pos) { return !world.riders.find(pos.rider)->info.is_cop; });
        const RiderId aim = last->rider;
        world.riders.find(aim)->orders.speed = 35;
        giveTask(world, *world.riders.find(aim), RideTask::PATROL);
        giveTask(world, rider, RideTask::CHASE, at(aim));
        caught += secondsUntil(world, 120, [&](const World& now) { return isDone(now, cop); }) < NEVER ? 1 : 0;
    }
    check(tried >= 8 && turned >= tried - 1 && stopped >= tried - 1 && caught >= tried - 2, std::format("police on {} tracks: {} turn round, {} stop, {} catch a rider", tried, turned, stopped, caught));
}

}  // namespace

int main(int argc, char** argv) {
    const std::string rom = argc > 1 ? argv[1] : TEST_ROM;
    const std::optional<Assets> assets = rom.empty() ? std::nullopt : loadAssets(readWholeFile(rom));
    if (!assets) {
        std::puts("skipped: no ROM");
        return 0;
    }
    const Content content = raceContent(*assets);
    s_map = &assets->world;
    testRidingBack(content);
    testChase(content);
    testFollow(content);
    testFollowRacer(content);
    testOvertakeAndFlee(content);
    testOthers(content);
    testGoTo(content);
    testStop(content);
    testStandings(content);
    testStartOfTrack(content);
    testTime(content);
    testWayOverStart(content);
    testGivenAgain(content);
    testRounds(content);
    testClearing(content);
    testPolice(content);
    testRebuilding(content);
    return finishTest("tasks_test");
}
