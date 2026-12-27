// The player's ROM becomes a race that rides by itself. That it rides as the original does is for tests/original.
#include <algorithm>
#include <cstdio>
#include <cstring>

#include "../assets/read_file.hpp"
#include "../check_test.hpp"
#include "../road_input.hpp"
#include "assets/asset_names.hpp"
#include "game/race/race_content.hpp"
#include "game/race/race_step.hpp"
#include "game/race/track_path.hpp"

namespace {

constexpr int RIDERS = 20;  // more than the original's grid had room for
constexpr int BIKES = 29;
constexpr int TRACKS = 58;
constexpr int RATE = RaceRules{}.steps_per_second;

std::vector<NewRider> someRiders(const Content& content) {
    std::vector<NewRider> riders;
    while (static_cast<int>(riders.size()) < RIDERS) {
        for (const auto& [id, kind] : content.bikes) {
            if (static_cast<int>(riders.size()) < RIDERS) {
                riders.push_back({"Rider", id, riders.empty() ? RiderControl::PLAYER : RiderControl::COMPUTER});
            }
        }
    }
    return riders;
}

void ride(World& world, const WorldMap& map, int steps) {
    std::vector<RiderInput> inputs(RIDERS);
    std::vector<RideEvent> events;
    for (int i = 0; i < steps; i++) {
        for (const auto [id, rider] : world.riders) {
            inputs[id.index] = roadInput(world, rider, static_cast<float>(id.index % 5) * 3 - 6);
        }
        events.clear();
        stepRace(world, map, inputs, events);
    }
}

// The original's bikes jump over the hills of Bumps N Jumps, but only when a step is long enough: at 50 and more a second
// not one of them does, in the original's own code. So nobody may make the steps shorter without noticing.
void testJumps(const Content& content, const WorldMap& map) {
    struct Pace {
        int rate;
        Handling handling = Handling::ORIGINAL;
        bool has_n64_jumps = false;
    };
    constexpr Pace PACES[] = {{17}, {20}, {25}, {30}, {60}, {20, Handling::QUICK}, {25, Handling::QUICK}, {60, Handling::ORIGINAL, true}};
    constexpr int HILLS[] = {100, 1200, 3400};  // metres from the start; he takes off in the next 100
    for (const auto& [rate, handling, has_n64_jumps] : PACES) {
        World world;
        world.content = content;
        world.rules.steps_per_second = rate;
        world.rules.handling = handling;
        world.rules.has_n64_jumps = has_n64_jumps;
        const NewRider rider = {"Player", *TextId::parse("base:bike_dumoto_500"), RiderControl::PLAYER};
        expect(startRace(world, baseId(TRACK_BUMPS_N_JUMPS), {&rider, 1}), "a race on Bumps N Jumps");
        float seconds[std::size(HILLS)] = {};
        int hill = -1;  // over which he flies
        std::vector<RideEvent> events;
        for (int i = 0; i < 90 * rate; i++) {
            const Rider& player = *world.riders.find({0, 1});
            const RiderInput input = roadInput(world, player, 0);
            events.clear();
            stepRace(world, map, {&input, 1}, events);
            const bool flies = player.machine.state == BikeState::AIRBORNE && !player.machine.tumbling;
            if (flies && hill < 0) {
                const auto found = std::ranges::find(HILLS, static_cast<int>(world.race.order[0].dist) / 100 * 100);
                hill = static_cast<int>(found - HILLS);
            } else if (!flies) {
                hill = -1;
            }
            if (hill >= 0 && hill < static_cast<int>(std::size(HILLS))) {
                seconds[hill] += world.rules.stepSeconds();
            }
        }
        std::printf("      %d steps a second%s: %.2f, %.2f and %.2f s in the air over the three hills\n", rate, handling == Handling::QUICK ? ", quick handling" : has_n64_jumps ? ", N64 jumps" : "", seconds[0], seconds[1], seconds[2]);
        if (rate <= 30 || has_n64_jumps) {
            expect(seconds[1] > 0.5f, "the player flies over the second hill");
        }
        if (rate == RATE || has_n64_jumps) {
            expect(seconds[0] > 0.5f && seconds[2] > 0.5f, "and over the first and the third at the usual rate and with faked jumps");
        }
    }
}

// The height of the road is found by following it from the start. On all tracks that has to be the road, also on bridges, in
// tunnels and where one road crosses another.
void testRoadHeights(const Content& content, const WorldMap& map) {
    constexpr float EVERY = 0.05f;  // of a curve
    constexpr float MOST_GRADE = 0.6f;
    const Ground ground = {map, content.ride_tuning.surfaces};
    int bridges = 0, marked_bridges = 0;
    int places = 0, on_road = 0, above_other_ground = 0, below_other_ground = 0, too_steep = 0;
    for (const auto& [id, kind] : content.tracks) {
        const TrackPath& path = *kind.path;
        std::optional<float> last;
        Vec2f last_place;
        for (int node = 0; node <= path.end; node += 2) {
            const bool is_marked = (path.nodes[static_cast<std::size_t>(node + 1)].flags & RoadNode::NO_PLACING) != 0;
            bridges += path.is_bridge[static_cast<std::size_t>(node / 2)];
            marked_bridges += is_marked && path.is_bridge[static_cast<std::size_t>(node / 2)] != 0 ? 1 : 0;
            for (float t = 0; t < 1; t += EVERY) {
                const Vec2f place = RR_bezier2Point(path.nodeCurve(node), t);
                const float height = roadHeight(path, ground, node, t);
                const auto ground_from = [&](float from) {
                    GroundPoint point;
                    point.x = place.x * GROUND_UNITS_PER_METRE;
                    point.y = place.y * GROUND_UNITS_PER_METRE;
                    point.z = from * GROUND_UNITS_PER_METRE;
                    RR_objUpdateGround(ground, point);
                    return point;
                };
                const GroundPoint there = ground_from(height + 1);
                places++;
                on_road += there.now.surface == Surface::ROAD && std::fabs(there.z / GROUND_UNITS_PER_METRE - height) < 1 ? 1 : 0;
                above_other_ground += ground_from(-250).z / GROUND_UNITS_PER_METRE < height - 3 ? 1 : 0;
                below_other_ground += ground_from(1000).z / GROUND_UNITS_PER_METRE > height + 3 ? 1 : 0;
                const float dist = last ? RR_vec2Distance(place, last_place) : 0;
                if (dist > 2 && std::fabs(height - *last) > dist * MOST_GRADE) {
                    too_steep++;
                }
                last = height;
                last_place = place;
            }
        }
    }
    std::printf("      the road's height at %d places: %d on a road, %d with other ground below, %d with other ground above, %d too steep\n", places, on_road, above_other_ground, below_other_ground, too_steep);
    std::printf("      %d curves lead over lower ground, %d of them marked\n", bridges, marked_bridges);
    expect(marked_bridges == 12, "both curves of the big bridge are known as one on all six tracks, and no other marked one is");
    expect(on_road > places * 97 / 100 && too_steep == 0, "the road's height is that of a road, everywhere without a step");
    expect(above_other_ground > 100 && below_other_ground > 100, "and there were bridges and tunnels among it");
}

// How long a player who is alone in the race lies on the ground after a crash behind `crash_at` metres, and where they go on.
struct Wait {
    float seconds = 0;
    float height = 0;
    float dist = 0;
    float height_later = 0;  // three seconds after that
};
Wait waitAfterCrash(const Content& content, const WorldMap& map, TrackNumber track, float crash_at, bool is_original) {
    World world;
    world.content = content;
    world.bugs.set(OriginalBug::LONG_WAIT_ON_BRIDGE, is_original);
    const NewRider rider = {"Player", *TextId::parse("base:bike_dumoto_500"), RiderControl::PLAYER};
    expect(startRace(world, baseId(track), {&rider, 1}), "a race over the bridge");
    std::vector<RideEvent> events;
    int crashed = -1;
    constexpr int LONGEST = 400 * RATE;
    for (int i = 0; i < LONGEST; i++) {
        Rider& player = *world.riders.find({0, 1});
        const RiderInput input = crashed < 0 ? roadInput(world, player, 1) : RiderInput{};
        if (crashed < 0 && !world.race.order.empty() && world.race.order[0].dist > crash_at) {
            if (player.machine.tumbling) {
                crashed = i;
            } else if (player.machine.state != BikeState::AIRBORNE) {
                player.machine.body.vel.z = 5;
                player.machine.body.ang_mom.x += 260;
            }
        }
        events.clear();
        stepRace(world, map, {&input, 1}, events);
        for (const RideEvent& event : events) {
            if (event.kind == RideEventKind::PUT_BACK && crashed >= 0) {
                Wait wait = {static_cast<float>(i - crashed) / RATE, event.place.z, world.race.order[0].dist};
                std::vector<RideEvent> later_events;
                for (int later = 0; later < 3 * RATE; later++) {
                    const RiderInput on = roadInput(world, *world.riders.find({0, 1}), 0);
                    stepRace(world, map, {&on, 1}, later_events);
                }
                wait.height_later = world.riders.find({0, 1})->machine.body.pos.z;
                return wait;
            }
        }
    }
    return {};
}

void testBigBridge(const Content& content, const WorldMap& map) {
    constexpr float ROAD_ABOVE_WATER = 55;
    struct Crash {
        TrackNumber track;
        float at;
        bool is_on_bridge;
    };
    for (const auto& [track, at, is_on_bridge] : {Crash{TRACK_BRIDGE_TOLL, 1500, false}, Crash{TRACK_BRIDGE_TOLL, 1930, true}, Crash{TRACK_BRIDGE_TOLL, 2230, true}, Crash{TRACK_WRONG_WAY, 800, true}}) {
        const Wait original = waitAfterCrash(content, map, track, at, true);
        const Wait changed = waitAfterCrash(content, map, track, at, false);
        std::printf("      crash on track %d at %.0f m: %.1f s down as in the original, to %.0f m at height %.1f; without the bug %.1f s, to %.0f m at height %.1f, then %.1f\n", static_cast<int>(track), at, original.seconds, original.dist,
                    original.height, changed.seconds, changed.dist, changed.height, changed.height_later);
        expect(is_on_bridge ? original.seconds > 20 : std::fabs(original.seconds - 5) < 0.2f, "the original keeps you down only on the bridge");
        expect(std::fabs(changed.seconds - 5) < 0.2f, "without the bug it is 5 seconds everywhere");
        expect(changed.height > ROAD_ABOVE_WATER && changed.height_later > ROAD_ABOVE_WATER, "and you go on upon the bridge, not below it");
    }
}

// Somebody comes into the race while its only rider is on the big bridge.
void testJoinOnBridge(const Content& content, const WorldMap& map) {
    constexpr float ON_BRIDGE = 2100;  // metres from the start
    constexpr float ROAD_ABOVE_WATER = 55;
    World world;
    world.content = content;
    const TextId bike = *TextId::parse("base:bike_dumoto_500");
    const NewRider rider = {"First", bike, RiderControl::PLAYER};
    expect(startRace(world, baseId(TRACK_BRIDGE_TOLL), {&rider, 1}), "a race over the bridge");
    constexpr int LONGEST = 200 * RATE;
    for (int i = 0; i < LONGEST && (world.race.order.empty() || world.race.order[0].dist < ON_BRIDGE); i++) {
        ride(world, map, 1);
    }
    const RiderId joined = addRider(world, "Second", bike, RiderControl::PLAYER);
    ride(world, map, 3 * RATE);
    const float height = world.riders.find(joined)->machine.body.pos.z;
    std::printf("      joined behind %.0f m, and is at height %.1f three seconds later\n", ON_BRIDGE, height);
    expect(height > ROAD_ABOVE_WATER, "who joins there rides on the bridge, not below it");
}

bool isSame(const Vec3f& a, const Vec3f& b) { return std::memcmp(&a, &b, sizeof(a)) == 0; }

}  // namespace

int main(int argc, char** argv) {
    World empty;
    const NewRider nobody = {"Nobody", *TextId::parse("base:no_such_bike")};
    expect(!startRace(empty, *TextId::parse("base:no_such_track"), {&nobody, 1}), "no race without a track");

    const std::string rom = argc > 1 ? argv[1] : TEST_ROM;
    if (rom.empty()) {
        std::puts("the rest skipped: no ROM");
        return finishTest("race_step_test");
    }
    const std::optional<Assets> assets = loadAssets(readWholeFile(rom));
    expect(assets.has_value(), "the ROM gives its assets");
    if (!assets) {
        return finishTest("race_step_test");
    }
    const Content content = raceContent(*assets);
    int bikes = 0, tracks = 0;
    for (const auto& [id, kind] : content.bikes) {
        bikes++;
        expect(kind.name_key.starts_with("bike."), (std::string("a bike has a name: ") + id.text()).c_str());
    }
    for (const auto& [id, kind] : content.tracks) {
        tracks++;
        expect(kind.name_key.starts_with("track."), (std::string("a track has a name: ") + id.text()).c_str());
        expect(kind.path != nullptr, "and a path");
        // Everywhere they get away from the grid.
        World world;
        world.content = content;
        expect(startRace(world, id, someRiders(content)), (std::string("a race starts on ") + id.text()).c_str());
        ride(world, assets->world, 8 * RATE);
        int riding = 0;
        for (const auto [rider_id, rider] : world.riders) {
            riding += rider.machine.odometer > 30 ? 1 : 0;
        }
        expect(riding > RIDERS / 2, (std::string("and most get away: ") + id.text()).c_str());
    }
    expect(bikes == BIKES, "all bikes are there");
    expect(tracks == TRACKS, "all tracks are there");

    testJumps(content, assets->world);
    testRoadHeights(content, assets->world);
    testBigBridge(content, assets->world);
    testJoinOnBridge(content, assets->world);

    // A copy rides on in the same way.
    World world;
    world.content = content;
    expect(startRace(world, baseId(TRACK_BAYSIDE), someRiders(content)), "a race on Bayside");
    ride(world, assets->world, 10 * RATE);
    World copy = world;
    ride(world, assets->world, 20 * RATE);
    ride(copy, assets->world, 20 * RATE);
    expect(world.random.seed == copy.random.seed, "a copy draws the same random numbers");
    for (const auto [id, rider] : world.riders) {
        const Rider& other = *copy.riders.find(id);
        expect(isSame(rider.machine.body.pos, other.machine.body.pos) && isSame(rider.body.body.pos, other.body.body.pos), "a copy of a race rides on in the same way");
    }
    std::printf("%d bikes, %d tracks\n", bikes, tracks);
    return finishTest("race_step_test");
}
