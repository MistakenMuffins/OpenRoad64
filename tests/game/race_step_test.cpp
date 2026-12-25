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
