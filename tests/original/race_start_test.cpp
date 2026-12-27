// The grid: everybody on his bike in his place, as the original leaves it before the first step of the countdown.
#include <cstdio>

#include "calls.hpp"
#include "game/core/float_mode.hpp"
#include "game/people/spawn.hpp"
#include "game/race/race.hpp"

namespace {

// These may differ. The random numbers are for the computer riders. The order and the places come from the first
// RR_raceTick, right after this and before anybody looks: until then the original has whatever was in the memory.
// So it has for the weapon's body until the first attack sets it up, and for the pose until the finish or a blow. And
// the original's clock for taunts and for riding elsewhere on the road runs since the console was switched on.
constexpr const char* MAY_DIFFER[] = {"the random seed", " info order", " info place", " info pose", " attack.weapon.", " cpu taunt_time", " cpu cruise_time"};

struct Start {
    RaceSetup setup;
    int players = 1;
};

bool mayDiffer(const Difference& difference) {
    return std::ranges::any_of(MAY_DIFFER, [&](const char* text) { return difference.member.find(text) != std::string::npos; });
}

int compareStart(const OriginalGame& game, const Start& start, int& riders, int& people) {
    constexpr std::size_t MOST_SHOWN = 12;
    OriginalRace race(game, start.setup);
    Cpu& cpu = race.console().cpu;
    GameMemory& memory = race.memory();
    // More players than the original's single race has: the others sit at the same machine.
    std::uint32_t seed = 0;
    bool is_seed_known = false;
    cpu.setProbe(memory.global("RR_raceGridSetup"), [&] {
        cpu.write32(memory.global("g_player_count"), static_cast<u32>(start.players));
        for (int i = 1; i < start.players; i++) {
            cpu.write16(memory.racerAddress(i) + at::Racer::is_cpu.offset, 0);
            cpu.write32(memory.racerAddress(i) + at::Racer::gang.offset, cpu.read32(memory.racerAddress(0) + at::Racer::gang.offset));
        }
    });
    // Who is "it" is drawn when everybody is there, and before the first bike.
    cpu.setProbe(memory.global("RR_bikeInit"), [&] {
        is_seed_known = true;
    });
    cpu.setProbe(memory.global("RR_racerInfoReset"), [&] { seed = is_seed_known ? seed : cpu.read32(memory.global("s_rand_seed")); });
    std::optional<std::uint32_t> people_seed;
    cpu.setProbe(memory.global("RR_propSpawn"), [&] { people_seed = people_seed.value_or(cpu.read32(memory.global("s_rand_seed"))); });
    std::vector<Difference> differences;
    bool was_compared = false;
    cpu.setProbe(memory.global("RR_raceTick"), [&] {
        if (was_compared) {
            return;
        }
        was_compared = true;
        const ConsoleFloats float_mode;
        RaceCopy copy = memory.makeCopy();
        memory.read(copy);
        World& world = copy.world;
        const float clock = world.race.clock;
        // The original keeps room for more.
        std::vector<RiderId> unused;
        for (auto [id, rider] : world.riders) {
            if (id.index >= world.race.order.size()) {
                unused.push_back(id);
            }
        }
        for (const RiderId id : unused) {
            world.riders.remove(id);
        }
        world.race.pickups.clear();
        world.random.seed = seed;  // who is "it"
        world.people.clear();
        world.race.people_spawned = 0;
        for (auto [id, rider] : world.riders) {
            const bool is_cop = rider.info.is_cop;
            // A computer rider's comes from who it is.
            rider.first_weapon = rider.control == RiderControl::COMPUTER ? rider.body.attack.selected : Weapon::NONE;
            rider.machine = {};
            rider.body = {};
            rider.path = {};
            rider.info = {};
            rider.info.is_cop = is_cop;
            rider.place = 9;
            rider.score = 9;
            riders++;
        }
        std::vector<RideEvent> events;
        Ride ride(world, game.map, makeStepLength(1.0f / 30), events);
        RR_raceGridSetup(ride);
        if (people_seed) {
            // The bikes took other random numbers than in the original.
            world.people.clear();
            world.race.people_spawned = 0;
            world.random.seed = *people_seed;
            placeFirstPeople(ride);
        }
        people += static_cast<int>(world.people.size());
        world.race.clock = clock;  // since the console was switched on
        for (auto [id, rider] : world.riders) {
            if (rider.control == RiderControl::COMPUTER) {
                rider.cpu.attack_time += clock;  // ours was set when the clock was 0
            }
        }
        differences = memory.compare(copy);
    });
    race.start();
    if (!was_compared) {
        std::printf("%s: there was no start\n", start.setup.name.c_str());
        return 1;
    }
    std::erase_if(differences, mayDiffer);
    if (!differences.empty()) {
        std::printf("%s: %zu members differ\n", start.setup.name.c_str(), differences.size());
        for (std::size_t i = 0; i < std::min(differences.size(), MOST_SHOWN); i++) {
            std::printf("    %s: original %s, ours %s\n", differences[i].member.c_str(), differences[i].original.c_str(), differences[i].ours.c_str());
        }
    }
    return static_cast<int>(differences.size());
}

}  // namespace

int main() {
    const std::shared_ptr<const OriginalGame> game = originalGameForTests();
    if (!game) {
        std::puts("race_start_test skipped: no ROM");
        return 0;
    }
    std::vector<Start> starts;
    for (const RaceSetup& race : standardRaces()) {
        starts.push_back({race});
    }
    starts.push_back({{.name = "circuit", .track = 39, .level = RaceLevel::LEVEL_2, .mode = GameMode::THREE_LAPS, .bike = 7}});
    starts.push_back({{.name = "deathmatch", .track = 41, .level = RaceLevel::LEVEL_2, .mode = GameMode::DEATHMATCH, .bike = 15}});
    // Without police, whom the original never has there: it could make a cop "it", and ours chooses once more then.
    starts.push_back({{.name = "tag", .track = 40, .level = RaceLevel::LEVEL_2, .mode = GameMode::TAG, .bike = 15, .police = 0}});
    starts.push_back({{.name = "tag, level 4", .track = 41, .level = RaceLevel::LEVEL_4, .mode = GameMode::TAG, .bike = 18, .riders = 7, .police = 0, .seed = 5}});
    starts.push_back({{.name = "chase", .track = 12, .level = RaceLevel::LEVEL_2, .mode = GameMode::COP, .bike = 2}});
    starts.push_back({{.name = "cop mode", .track = 31, .level = RaceLevel::COP, .mode = GameMode::COP, .bike = 31, .riders = 7, .police = 3}});
    starts.push_back({{.name = "alone", .track = 13, .bike = 2, .riders = 1, .police = 0}});
    starts.push_back({{.name = "three players", .track = 14, .level = RaceLevel::LEVEL_3, .bike = 12}, 3});
    starts.push_back({{.name = "ped hunt", .track = 9, .mode = GameMode::PED_HUNT, .bike = 6, .police = 0, .people_per_km = 6, .multi_players = 2}, 2});
    int differences = 0;
    int riders = 0;
    int people = 0;
    for (const Start& start : starts) {
        try {
            differences += compareStart(*game, start, riders, people);
        } catch (const std::exception& stopped) {
            std::printf("%s stopped: %s\n", start.setup.name.c_str(), stopped.what());
            differences++;
        }
    }
    std::printf("%zu starts with %d riders and %d people: %d differences\nrace_start_test %s\n", starts.size(), riders, people, differences, differences == 0 && people == 4 ? "passed" : "FAILED");
    return differences == 0 && people == 4 ? 0 : 1;
}
