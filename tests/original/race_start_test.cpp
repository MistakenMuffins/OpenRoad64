// The grid: everybody on his bike in his place, as the original leaves it before the first step of the countdown.
#include <cstdio>
#include <optional>

#include "calls.hpp"
#include "game/core/float_mode.hpp"
#include "game/race/race.hpp"

namespace {

// These may differ. The random numbers are for the computer riders. The order and the places come from the first
// RR_raceTick, right after this and before anybody looks: until then the original has whatever was in the memory. And
// the original's clock for taunts and for riding elsewhere on the road runs since the console was switched on.
constexpr const char* MAY_DIFFER[] = {"the random seed", " info order", " info place", " cpu taunt_time", " cpu cruise_time"};

struct Start {
    RaceSetup setup;
    int players = 1;
};

bool mayDiffer(const Difference& difference) {
    return std::ranges::any_of(MAY_DIFFER, [&](const char* text) { return difference.member.find(text) != std::string::npos; });
}

int compareStart(const OriginalGame& game, const Start& start, int& riders) {
    constexpr std::size_t MOST_SHOWN = 12;
    OriginalRace race(game, start.setup);
    Cpu& cpu = race.console().cpu;
    GameMemory& memory = race.memory();
    // More players than the original's single race has: the others sit at the same machine.
    cpu.setProbe(memory.global("RR_raceGridSetup"), [&] {
        cpu.write32(memory.global("g_player_count"), static_cast<u32>(start.players));
        for (int i = 1; i < start.players; i++) {
            cpu.write16(memory.racerAddress(i) + at::Racer::is_cpu.offset, 0);
        }
    });
    // What it draws before the computer's riders isn't ours.
    std::optional<u32> seed;
    cpu.setProbe(memory.global("RR_cpuInit"), [&] {
        if (!seed) {
            seed = cpu.read32(memory.global("s_rand_seed"));
        }
    });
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
        for (auto [id, rider] : world.riders) {
            const bool is_cop = rider.info.is_cop;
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
        world.random.seed = seed.value_or(world.random.seed);
        RR_raceGridSetup(ride);
        world.race.clock = clock;  // since the console was switched on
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
    starts.push_back({{.name = "chase", .track = 12, .level = RaceLevel::LEVEL_2, .mode = GameMode::COP, .bike = 2}});
    starts.push_back({{.name = "alone", .track = 13, .bike = 2, .riders = 1, .police = 0}});
    starts.push_back({{.name = "three players", .track = 14, .level = RaceLevel::LEVEL_3, .bike = 12}, 3});
    int differences = 0;
    int riders = 0;
    for (const Start& start : starts) {
        try {
            differences += compareStart(*game, start, riders);
        } catch (const std::exception& stopped) {
            std::printf("%s stopped: %s\n", start.setup.name.c_str(), stopped.what());
            differences++;
        }
    }
    std::printf("%zu starts with %d riders: %d differences\nrace_start_test %s\n", starts.size(), riders, differences, differences == 0 ? "passed" : "FAILED");
    return differences == 0 ? 0 : 1;
}
