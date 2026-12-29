// "Always show cars": does each vehicle drive off exactly where it has stood since the start, and does it stand where it has left?
// Needs the ROM, as the vehicles and roads come from there.
#include "race_view/standing_vehicles.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <format>
#include <string>

#include "../assets/read_file.hpp"
#include "../check_test.hpp"
#include "../road_input.hpp"
#include "assets/asset_names.hpp"
#include "assets/assets.hpp"
#include "game/race/live_changes.hpp"
#include "game/race/race_content.hpp"
#include "game/race/race_step.hpp"

namespace {

// How far two poses are from each other, in metres and in the parts of a quaternion.
float gapOf(const ThingPlace& a, const ThingPlace& b) {
    const Quat &p = a.rotation, &q = b.rotation;
    return RR_vec3Distance(a.place, b.place) + 1 - std::fabs(p.x * q.x + p.y * q.y + p.z * q.z + p.w * q.w);
}

struct Counts {
    int came = 0, jumped = 0;        // of those that came: not from where one stood
    int refused = 0;                 // stood there, but never came
    int left = 0, stayed = 0;        // of those that left: still to be seen
    int twice = 0;
};

class Race {
public:
    Race(const Content& content, const WorldMap& map, const TextId& track, int players, float per_km) : m_map(map) {
        world.content = content;
        world.rules.has_planned_vehicles = true;
        world.rules.vehicles_per_km = per_km;
        world.rules.police.per_km = 1;
        std::vector<NewRider> riders;
        for (int i = 0; i < players + 4; i++) {
            riders.push_back({std::to_string(i), content.bikes[0].id, i < players ? RiderControl::PLAYER : RiderControl::COMPUTER});
        }
        expect(startRace(world, track, riders), "a race");
        step();
    }

    void step() {
        std::vector<RiderInput> inputs;
        for (auto [id, rider] : world.riders) {
            inputs.resize(id.index + 1);
            inputs[id.index] = roadInput(world, rider, static_cast<float>(id.index % 3) * 2 - 2);
            rider.machine.health = rider.machine.max_health;  // crashes for ever
        }
        const std::vector<StandingVehicle> stood(standing.coming().begin(), standing.coming().end());
        const std::vector<ShownVehicle> before = shown;
        const std::size_t left_before = standing.left().size();
        m_events.clear();
        stepRace(world, m_map, inputs, m_events);
        updateShownVehicles(shown, world);
        standing.step(world, m_map, before);

        int came = 0;
        for (const ShownVehicle& car : shown) {
            const bool is_new = std::ranges::find(before, car.id, &ShownVehicle::id) == before.end();
            if (is_new && car.leaves_when_far) {
                came++;
                const auto is_it = [&](const StandingVehicle& other) { return other.object_kind == car.object_kind && gapOf(other.place, car.now) < 0.001f; };
                counts.jumped += std::ranges::any_of(stood, is_it) ? 0 : 1;
                counts.twice += std::ranges::any_of(standing.coming(), is_it) ? 1 : 0;
            }
        }
        const int gone = static_cast<int>(std::ranges::count_if(before, [&](const ShownVehicle& car) { return world.vehicles.find(car.id) == nullptr; }));
        counts.came += came;
        counts.refused += stood.empty() ? 0 : static_cast<int>(stood.size()) - static_cast<int>(standing.coming().size()) - came;
        counts.left += gone;
        counts.stayed += static_cast<int>(standing.left().size() - left_before);
        for (const StandingVehicle& car : standing.left()) {
            counts.twice += world.vehicles.find(car.was) != nullptr ? 1 : 0;
        }
    }
    void run(int seconds) {
        for (int i = 0; i < seconds * world.rules.steps_per_second && world.race.phase != RacePhase::OVER; i++) {
            step();
        }
    }

    World world;
    std::vector<ShownVehicle> shown;
    StandingVehicles standing;
    Counts counts;

private:
    const WorldMap& m_map;
    std::vector<RideEvent> m_events;
};

void testRaces(const Content& content, const WorldMap& map) {
    constexpr int EVERY = 5;  // of the tracks
    for (const float per_km : {1.5f, 9.0f}) {
        Counts all;
        int number = 0;
        for (const auto& [id, track] : content.tracks) {
            if (number++ % EVERY != 0) {
                continue;
            }
            Race race(content, map, id, per_km > 5 ? 1 : 2, per_km);
            race.run(400);
            const Counts& counts = race.counts;
            all.came += counts.came, all.jumped += counts.jumped, all.refused += counts.refused;
            all.left += counts.left, all.stayed += counts.stayed, all.twice += counts.twice;
        }
        std::printf("      %.1f for each km: %d came, %d stood there and never did, %d left\n", static_cast<double>(per_km), all.came, all.refused, all.left);
        expect(all.came > 100 && all.jumped == 0, "each drives off where it has stood since the start, as the same model");
        expect(all.refused * 50 < all.came, "hardly one goes without having driven");
        expect(all.left > 100 && all.stayed == all.left && all.twice == 0, "each stands where it has left, and none is there twice");
    }
}

std::vector<float> placesOf(const StandingVehicles& standing) {
    std::vector<float> places;
    for (const std::span<const StandingVehicle> cars : {standing.coming(), standing.left()}) {
        for (const StandingVehicle& car : cars) {
            places.insert(places.end(), {car.place.place.x, car.place.place.y, car.place.place.z, car.left_at});
        }
    }
    return places;
}

// What isn't just one step after the other.
void testJumps(const Content& content, const WorldMap& map) {
    Race race(content, map, baseId(TRACK_BAYSIDE), 1, 9);
    setTraffic(race.world, 5);
    race.step();
    const std::size_t fewer = race.standing.coming().size();
    setTraffic(race.world, 9);
    race.step();
    expect(fewer > 5 && fewer < race.standing.coming().size(), "a mod that changes the traffic during the countdown changes who stands there");
    race.run(60);
    expect(race.counts.jumped == 0 && race.counts.came > 5 && !race.standing.left().empty(), "and those are the ones who come");

    StandingVehicles again = race.standing;
    const std::vector<ShownVehicle> before = race.shown;
    race.step();
    const std::vector<float> right = placesOf(race.standing);
    again.step(race.world, map, before);
    again.takeBack();
    again.step(race.world, map, before);
    expect(placesOf(again) == right, "a step that is done again changes nothing");

    const auto count = [](const StandingVehicles& standing) { return standing.left().size(); };
    const World then = race.world;
    const std::size_t left_then = count(race.standing);
    StandingVehicles skipping = race.standing;
    std::vector<ShownVehicle> last_seen = race.shown;
    while (count(race.standing) < left_then + 3) {
        for (int i = 0; i < 5; i++) {
            race.step();
        }
        skipping.step(race.world, map, last_seen);  // online some steps are left out now and then
        last_seen = race.shown;
    }
    expect(count(skipping) == count(race.standing), "those that have left also stay if steps are left out");
    skipping.step(then, map, last_seen);
    expect(count(skipping) == left_then, "back in a replay, those stand there that had left by then");

    StandingVehicles late;
    late.step(race.world, map, {});
    expect(late.left().empty() && late.coming().size() == race.standing.coming().size(), "who joins late sees all that still come");

    const StandingVehicle& last = race.standing.left().back();
    const Vec3f far = {last.place.place.x + 300, last.place.place.y, 0}, near = {far.x - 100, far.y, 0};
    const std::size_t left = race.standing.left().size();
    race.standing.look({&far, 1});
    const bool all_stay = race.standing.left().size() == left;
    race.standing.look({&near, 1});
    expect(all_stay && race.standing.left().size() < left, "whoever comes near again finds the road empty");
}

}  // namespace

int main() {
    if (std::string(TEST_ROM).empty()) {
        std::puts("skipped: no ROM");
        return finishTest("standing_vehicles_test");
    }
    const std::optional<Assets> assets = loadAssets(readWholeFile(TEST_ROM));
    expect(assets.has_value(), "the ROM gives its assets");
    if (assets) {
        const Content content = raceContent(*assets);
        testRaces(content, assets->world);
        testJumps(content, assets->world);
    }
    return finishTest("standing_vehicles_test");
}
