// What a race of one player never calls: several players in one race, one of whom falls far behind, and the arrow
// that shows the way. Called by hand in the middle of the original's races, and compared like all other calls.
#include <algorithm>
#include <cstdio>

#include "calls.hpp"
#include "game/core/float_mode.hpp"
#include "game/race/put_back.hpp"
#include "game/race/race.hpp"
#include "game/race/racer_info.hpp"
#include "game/race/rules.hpp"

namespace {

constexpr int PLAYERS = 4;

struct Count {
    int calls = 0;
    int happened = 0;  // was put back, or had an arrow to turn
    int differences = 0;
};

class HandCalls {
public:
    HandCalls(const OriginalGame& game, const RaceSetup& setup) : m_race(game, setup), m_cpu(m_race.console().cpu), m_copy(m_race.memory().makeCopy()) {
        m_random.seed = setup.seed;
    }

    void run() {
        constexpr int EVERY = 10;  // steps
        m_race.start();
        testFinish();
        for (int step = 0; m_race.step(); step++) {
            if (step % EVERY != 0) {
                continue;
            }
            for (int i = 0; i < PLAYERS; i++) {
                const Registers registers = m_cpu.regs;
                m_cpu.mark();
                testCatchUp();
                m_cpu.rewind();
                testArrow();
                m_cpu.rewind();
                m_cpu.regs = registers;
            }
        }
    }

    Count catch_up;
    Count arrow;

    Count finish;

private:
    // The race is over: whoever was the police can't ride on.
    void testFinish() {
        GameMemory& memory = m_race.memory();
        const ConsoleFloats float_mode;
        const Registers registers = m_cpu.regs;
        m_cpu.mark();
        for (const GameMode mode : {GameMode::COP, GameMode::THRASH}) {
            memory.read(m_copy);
            m_copy.world.rules.mode = mode;
            memory.write(m_copy);
            std::vector<RideEvent> events;
            Ride ride(m_copy.world, memory.map(), memory.stepLength(), events);
            RR_raceFinish(ride);
            m_race.console().callInt("RR_raceFinish");
            finish.calls++;
            finish.happened += m_copy.world.riders.find({0, 1})->controls_filter == ControlsFilter::NO_CONTROLS ? 1 : 0;
            report("RR_raceFinish", finish, memory.compare(m_copy));
            m_cpu.rewind();
        }
        m_cpu.regs = registers;
    }

    // Several players, spread over the track.
    Rider& makeRace(const Ride& ride) {
        World& world = m_copy.world;
        RaceState& race = world.race;
        for (std::size_t i = 0; i < race.order.size(); i++) {
            const TrackPos& place = race.order[i];
            Rider& rider = *world.riders.find(place.rider);
            if (place.rider.index < static_cast<u32>(PLAYERS)) {
                rider.control = RiderControl::PLAYER;
            }
            RR_racerInfoMove(ride.path, rider.info, 2 * RR_randI(m_random, ride.path.end / 2), RR_rand01(m_random));
            rider.machine.tumbling = RR_randI(m_random, 6) == 0;
            rider.machine.crash_timer = RR_randF(m_random, 7);
        }
        for (TrackPos& place : race.order) {
            place.dist = RR_racerInfoDist(ride, *world.riders.find(place.rider));
        }
        std::ranges::stable_sort(race.order, std::greater(), &TrackPos::dist);
        race.leader = -1;
        for (std::size_t i = 0; i < race.order.size(); i++) {
            Rider& rider = *world.riders.find(race.order[i].rider);
            rider.order = static_cast<int>(i);
            if (race.leader == -1 && rider.control == RiderControl::PLAYER) {
                race.leader = rider.order;
            }
        }
        race.can_put_back = RR_randI(m_random, 8) != 0;
        return *world.riders.find({static_cast<u32>(RR_randI(m_random, PLAYERS)), 1});
    }

    void testCatchUp() {
        GameMemory& memory = m_race.memory();
        const ConsoleFloats float_mode;
        memory.read(m_copy);
        std::vector<RideEvent> events;
        // The original can't load the ground there now: we take the same part of the map as it has.
        Ride ride(m_copy.world, memory.map(), memory.stepLength(), events);
        Rider& rider = makeRace(ride);
        rider.machine.health = RR_randF(m_random, 60);
        memory.write(m_copy);
        m_cpu.write16(memory.global("g_cells_load_ran") + 2 * rider.machine.racer.index, 1);
        const float health = rider.machine.health;
        RR_racerCatchUp(ride, rider);
        m_race.console().callInt("RR_racerCatchUp", memory.racerAddress(static_cast<int>(rider.machine.racer.index)));
        const std::vector<Difference> differences = memory.compare(m_copy);
        catch_up.calls++;
        catch_up.happened += rider.machine.health != health ? 1 : 0;
        report("RR_racerCatchUp", catch_up, differences);
    }

    void testArrow() {
        constexpr u32 COLORS = Console::SCRATCH;
        GameMemory& memory = m_race.memory();
        const ConsoleFloats float_mode;
        memory.read(m_copy);
        std::vector<RideEvent> events;
        const Ride ride(m_copy.world, memory.map(), memory.stepLength(), events);
        Rider& rider = makeRace(ride);
        rider.path.off_since = RR_randI(m_random, 3) == 0 ? 1.0f : -1.0f;
        rider.info.off_track = RR_randI(m_random, 3) == 0;
        rider.path.way_angle = RR_randF(m_random, 6) - 3;
        m_copy.world.race.clock = 0.3f;  // the arrow for a turn is shown, not between two blinks
        memory.write(m_copy);
        const RacerArrow ours = RR_racerArrow(ride.path, m_copy.world, rider);
        const u32 original = m_race.console().callInt("RR_racerArrow", rider.machine.racer.index, COLORS, COLORS + 4, COLORS + 8);
        arrow.calls++;
        arrow.happened += ours.kind != TurnKind::NONE ? 1 : 0;
        std::vector<Difference> differences;
        if (original != static_cast<u32>(ours.kind)) {
            differences.push_back({"the arrow", std::to_string(original), std::to_string(static_cast<int>(ours.kind))});
        }
        constexpr float GREEN[] = {1.0f, 0.75f, 0.5f};
        if (!rider.machine.tumbling && m_cpu.readFloat(COLORS + 4) != GREEN[static_cast<int>(ours.reason)]) {
            differences.push_back({"the reason", std::to_string(m_cpu.readFloat(COLORS + 4)), std::to_string(static_cast<int>(ours.reason))});
        }
        report("RR_racerArrow", arrow, differences);
    }

    void report(const char* function, Count& count, const std::vector<Difference>& differences) {
        constexpr int MOST_SHOWN = 3;
        constexpr std::size_t MOST_MEMBERS = 12;
        if (differences.empty() || count.differences++ >= MOST_SHOWN) {
            return;
        }
        std::printf("    %s in race \"%s\", call %d: %zu members differ\n", function, m_race.setup().name.c_str(), count.calls, differences.size());
        for (std::size_t i = 0; i < std::min(differences.size(), MOST_MEMBERS); i++) {
            std::printf("      %s: original %s, ours %s\n", differences[i].member.c_str(), differences[i].original.c_str(), differences[i].ours.c_str());
        }
    }

    OriginalRace m_race;
    Cpu& m_cpu;
    RaceCopy m_copy;
    Random m_random;
};

}  // namespace

int main() {
    const std::shared_ptr<const OriginalGame> game = originalGameForTests();
    if (!game) {
        std::puts("race_hand_test skipped: no ROM");
        return 0;
    }
    std::vector<RaceSetup> races(standardRaces().begin(), standardRaces().begin() + 4);
    races.push_back({.name = "one lap", .track = 40, .level = RaceLevel::LEVEL_2, .mode = GameMode::ONE_LAP, .bike = 4, .driver = Driver::WILD, .seed = 9});
    bool is_right = true;
    Count catch_up, arrow, finish;
    const auto add = [](Count& all, const Count& more) {
        all.calls += more.calls;
        all.happened += more.happened;
        all.differences += more.differences;
    };
    for (RaceSetup& race : races) {
        race.left_out = {"RR_trafficSpawn", "RR_copSpawn", "RR_propSpawn", "RR_pickupSpawn", "RR_cpuReset"};
        HandCalls calls(*game, race);
        try {
            calls.run();
        } catch (const std::exception& stopped) {
            std::printf("race \"%s\" stopped: %s\n", race.name.c_str(), stopped.what());
            is_right = false;
        }
        add(catch_up, calls.catch_up);
        add(arrow, calls.arrow);
        add(finish, calls.finish);
    }
    std::printf("RR_racerCatchUp: %d calls, %d put back, %d differences\nRR_racerArrow: %d calls, %d arrows, %d differences\n", catch_up.calls, catch_up.happened,
                catch_up.differences, arrow.calls, arrow.happened, arrow.differences);
    std::printf("RR_raceFinish: %d calls, %d took the controls, %d differences\n", finish.calls, finish.happened, finish.differences);
    is_right = is_right && finish.differences == 0 && finish.happened > 0 && catch_up.differences == 0 && arrow.differences == 0 && catch_up.happened > 0 && arrow.happened > 0;
    std::printf("race_hand_test %s\n", is_right ? "passed" : "FAILED");
    return is_right ? 0 : 1;
}
