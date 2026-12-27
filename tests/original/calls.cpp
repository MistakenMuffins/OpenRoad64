#include "calls.hpp"

#include <atomic>
#include <bit>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <format>
#include <map>
#include <mutex>
#include <set>
#include <thread>

#include "game/core/float_mode.hpp"

// --- The arguments ---

namespace {

constexpr int A0_ARGUMENTS = 4;     // the first four are in registers, the others on the stack
constexpr u32 FIRST_FLOAT_REGISTER = 12;

bool isSame(float a, float b) { return std::bit_cast<u32>(a) == std::bit_cast<u32>(b) || (std::isnan(a) && std::isnan(b)); }

}  // namespace

Call::Call(GameMemory& memory, World& world, const Registers& registers)
    : m_memory(memory), m_world(world), m_ride(world, memory.map(), memory.stepLength(), m_events), m_registers(registers) {}

u32 Call::raw(int argument) const {
    if (argument < A0_ARGUMENTS) {
        return static_cast<u32>(m_registers.gpr[A0 + argument]);
    }
    return m_memory.console().cpu.read32(static_cast<u32>(m_registers.gpr[SP]) + 4 * static_cast<u32>(argument));
}


float Call::real(int argument) const { return std::bit_cast<float>(raw(argument)); }

float Call::realFirst(int argument) const { return std::bit_cast<float>(m_registers.fpr[FIRST_FLOAT_REGISTER + 2 * static_cast<u32>(argument)]); }

void Call::changeReal(int argument, float value) {
    const auto place = static_cast<std::size_t>(A0 + argument);  // not for those on the stack
    m_registers.gpr[place] = static_cast<s32>(std::bit_cast<u32>(value));
    m_memory.console().cpu.regs.gpr[place] = m_registers.gpr[place];
}

void Call::changeRealFirst(int argument, float value) {
    const std::size_t place = FIRST_FLOAT_REGISTER + 2 * static_cast<std::size_t>(argument);
    m_registers.fpr[place] = std::bit_cast<u32>(value);
    m_memory.console().cpu.regs.fpr[place] = m_registers.fpr[place];
}

void Call::skip(const char* why) { throw Skipped{why}; }

::Rider& Call::riderOf(RiderId id) {
    ::Rider* const rider = m_world.riders.find(id);
    if (rider == nullptr) {
        skip("not about a rider of the race");
    }
    return *rider;
}

::Rider& Call::racer(int argument) { return riderOf(m_memory.riderAt(raw(argument))); }
Bike& Call::bike(int argument) { return riderOf(m_memory.riderOfBike(raw(argument))).machine; }
RiderBody& Call::rider(int argument) { return riderOf(m_memory.riderOfBody(raw(argument))).body; }

VehicleId Call::vehicleId(int argument) {
    const VehicleId id = m_memory.vehicleAt(m_world, raw(argument));
    if (!id) {
        skip("a vehicle that isn't in the race yet");
    }
    return id;
}

PersonId Call::personId(int argument) {
    const PersonId id = m_memory.personAt(m_world, raw(argument));
    if (!id) {
        skip("a person who isn't in the race yet, or any more");
    }
    return id;
}

::Rider& Call::owner(const Bike& bike) {
    for (auto [id, rider] : m_world.riders) {
        if (&rider.machine == &bike) {
            return rider;
        }
    }
    skip("a bike without a rider");
}

const BikeKind& Call::kind(const Bike& bike) {
    const BikeKind* const kind = m_world.content.bikes.find(owner(bike).bike);
    if (kind == nullptr) {
        skip("a kind of bike that we don't have");
    }
    return *kind;
}

namespace {

// The entry for that address, made if there is none.
template <typename List, typename Read>
auto& looseAt(List& list, u32 address, int argument, Read read) {
    for (auto& entry : list) {
        if (entry.address == address) {
            return entry.value;
        }
    }
    list.push_back({address, argument, {}});
    read(list.back().value);
    return list.back().value;
}

}  // namespace

Body& Call::body(int argument) {
    const u32 address = raw(argument);
    if (const RiderId id = m_memory.riderOfBike(address - at::Bike::body.offset)) {
        return riderOf(id).machine.body;
    }
    if (const RiderId id = m_memory.riderOfBody(address - at::Rider::body.offset)) {
        return riderOf(id).body.body;
    }
    if (const RiderId id = m_memory.riderOfBody(address - at::Rider::attack.offset - at::RiderAttack::weapon.offset)) {
        return riderOf(id).body.attack.body;
    }
    if (Vehicle* const car = m_world.vehicles.find(m_memory.vehicleAt(m_world, address - at::Traffic::body.offset))) {
        return car->body;
    }
    if (Person* const person = m_world.people.find(m_memory.personAt(m_world, address - at::Prop::body.offset))) {
        return person->body;
    }
    return looseAt(m_bodies, address, argument, [&](Body& body) { m_memory.readBody(address, body); });
}

BikeWheel& Call::wheel(int argument) {
    const u32 address = raw(argument);
    for (u32 i = 0; i < WHEEL_COUNT; i++) {
        if (const RiderId id = m_memory.riderOfBike(address - at::Bike::wheel.offset - i * at::BikeWheel::SIZE)) {
            return riderOf(id).machine.wheel.values[i];
        }
    }
    skip("a wheel of nobody in the race");
}

GroundPoint& Call::point(int argument) {
    const u32 address = raw(argument);
    for (u32 i = 0; i < BIKE_POINT_COUNT; i++) {
        if (const RiderId id = m_memory.riderOfBike(address - at::Bike::obj.offset - i * at::Obj::SIZE)) {
            return riderOf(id).machine.obj.values[i];
        }
    }
    for (u32 i = 0; i < BODY_END_COUNT; i++) {
        if (const RiderId id = m_memory.riderOfBody(address - at::Rider::obj.offset - i * at::Obj::SIZE)) {
            return riderOf(id).body.obj.values[i];
        }
    }
    for (u32 i = 0; i < std::tuple_size_v<decltype(Vehicle::obj)>; i++) {
        if (Vehicle* const car = m_world.vehicles.find(m_memory.vehicleAt(m_world, address - at::Traffic::obj.offset - i * at::Obj::SIZE))) {
            return car->obj[i];
        }
    }
    for (u32 i = 0; i < BODY_END_COUNT; i++) {
        if (Person* const person = m_world.people.find(m_memory.personAt(m_world, address - at::Prop::obj.offset - i * at::Obj::SIZE))) {
            return person->obj.values[i];
        }
    }
    return looseAt(m_points, address, argument, [&](GroundPoint& point) { m_memory.readPoint(address, point); });
}

Vec3f& Call::vec3At(u32 address, int argument) {
    if (Vec3f* const member = m_memory.findVec3(m_world, address)) {
        return *member;
    }
    Cpu& cpu = m_memory.console().cpu;
    return looseAt(m_vec3s, address, argument, [&](Vec3f& v) { v = {cpu.readFloat(address), cpu.readFloat(address + 4), cpu.readFloat(address + 8)}; });
}

Vec2f& Call::vec2(int argument) {
    const u32 address = raw(argument);
    Cpu& cpu = m_memory.console().cpu;
    return looseAt(m_vec2s, address, argument, [&](Vec2f& v) { v = {cpu.readFloat(address), cpu.readFloat(address + 4)}; });
}

float& Call::number(int argument) {
    const u32 address = raw(argument);
    if (float* const member = m_memory.findNumber(m_world, address)) {
        return *member;
    }
    return looseAt(m_numbers, address, argument, [&](float& number) { number = m_memory.console().cpu.readFloat(address); });
}

void Call::result(float value) {
    m_result_kind = Result::FLOAT;
    m_float_result = value;
}

void Call::result(int value) {
    m_result_kind = Result::INT;
    m_int_result = value;
}

void Call::writeLoose() {
    Cpu& cpu = m_memory.console().cpu;
    for (auto& entry : m_bodies) {
        m_memory.writeBody(entry.address, entry.value);
    }
    for (auto& entry : m_points) {
        m_memory.writePoint(entry.address, entry.value);
    }
    for (auto& entry : m_vec3s) {
        cpu.writeFloat(entry.address, entry.value.x);
        cpu.writeFloat(entry.address + 4, entry.value.y);
        cpu.writeFloat(entry.address + 8, entry.value.z);
    }
    for (auto& entry : m_vec2s) {
        cpu.writeFloat(entry.address, entry.value.x);
        cpu.writeFloat(entry.address + 4, entry.value.y);
    }
    for (auto& entry : m_numbers) {
        cpu.writeFloat(entry.address, entry.value);
    }
}

// After the original has run.
std::vector<Difference> Call::compareLoose() {
    Cpu& cpu = m_memory.console().cpu;
    std::vector<Difference> differences;
    const auto compare = [&](const std::string& name, u32 address, float ours) {
        const float original = cpu.readFloat(address);
        if (!isSame(original, ours)) {
            differences.push_back({name, std::format("{:.9g}", original), std::format("{:.9g}", ours)});
        }
    };
    const auto append = [&](const std::vector<Difference>& more) { differences.insert(differences.end(), more.begin(), more.end()); };
    for (auto& entry : m_bodies) {
        append(m_memory.compareBody(entry.address, entry.value, std::format("argument {} ", entry.argument)));
    }
    for (auto& entry : m_points) {
        append(m_memory.comparePoint(entry.address, entry.value, std::format("argument {} ", entry.argument)));
    }
    for (auto& entry : m_vec3s) {
        compare(std::format("argument {} x", entry.argument), entry.address, entry.value.x);
        compare(std::format("argument {} y", entry.argument), entry.address + 4, entry.value.y);
        compare(std::format("argument {} z", entry.argument), entry.address + 8, entry.value.z);
    }
    for (auto& entry : m_vec2s) {
        compare(std::format("argument {} x", entry.argument), entry.address, entry.value.x);
        compare(std::format("argument {} y", entry.argument), entry.address + 4, entry.value.y);
    }
    for (auto& entry : m_numbers) {
        compare(std::format("argument {}", entry.argument), entry.address, entry.value);
    }
    for (const Left& left : m_left) {
        const int original = cpu.read16(raw(left.argument)) & left.mask;
        if (original != (left.value & left.mask)) {
            differences.push_back({std::format("argument {}", left.argument), std::format("{:#x}", original), std::format("{:#x}", left.value & left.mask)});
        }
    }
    if (m_result_kind == Result::FLOAT) {
        const float original = std::bit_cast<float>(cpu.regs.fpr[0]);
        if (!isSame(original, m_float_result)) {
            differences.push_back({"the result", std::format("{:.9g}", original), std::format("{:.9g}", m_float_result)});
        }
    } else if (m_result_kind == Result::INT) {
        const int original = static_cast<int>(cpu.regs.gpr[V0]);
        if (original != m_int_result) {
            differences.push_back({"the result", std::to_string(original), std::to_string(m_int_result)});
        }
    }
    return differences;
}

// --- Variations ---

void vary(Random& random, float& number, float most) {
    const int kind = RR_randI(random, 10);
    if (kind == 0) {
        number = 0;
    } else if (kind == 1) {
        number = -number;
    } else {
        number += RR_randF(random, 2 * most) - most;
    }
}

void vary(Random& random, Vec3f& v, float most) {
    vary(random, v.x, most);
    vary(random, v.y, most);
    vary(random, v.z, most);
}

// --- The test ---

namespace {

constexpr int MOST_SHOWN = 3;             // calls with differences, for each function
constexpr std::size_t MOST_MEMBERS = 12;  // of each

struct Tally {
    long long calls = 0;
    long long variations = 0;
    long long different = 0;
    long long switched = 0;    // differ as they should without the bug
    long long impossible = 0;  // variations that would have stopped the console
    std::map<std::string, long long> skipped;
    std::map<std::string, long long> members;  // that differ, in how many calls: so that those shown can't hide others
    std::vector<std::string> shown;
};

// "racer 3 bike wheel[1].omega" and the same of all others are one kind.
std::string kindOf(const std::string& member) {
    std::string kind;
    for (const char c : member) {
        if (std::isdigit(static_cast<unsigned char>(c)) == 0) {
            kind += c;
        } else if (!kind.ends_with('#')) {
            kind += '#';
        }
    }
    return kind;
}

}  // namespace

// Stands at the functions of one race.
class CallTester {
public:
    CallTester(OriginalRace& race, const std::vector<CallCheck>& checks) : m_race(race), m_checks(checks), m_tallies(checks.size()) {
        m_random.seed = race.setup().seed * 77 + 1;
        for (std::size_t i = 0; i < checks.size(); i++) {
            const u32 address = race.memory().global(checks[i].function);
            race.console().cpu.setWrapper(address, [this, i, address] { check(i, address); });
        }
    }
    const std::vector<Tally>& tallies() const { return m_tallies; }

private:
    void check(std::size_t number, u32 address) {
        const CallCheck& wanted = m_checks[number];
        Tally& tally = m_tallies[number];
        Console& console = m_race.console();
        if (m_is_varying || tally.calls++ % wanted.only_every != 0) {
            console.runWrapped(address);
            return;
        }
        if (wanted.variations > 0 && m_depth == 0) {
            tryVariations(number, address);
        }
        compare(number, address, nullptr);
    }

    // Tries the same call again and again, each time a little changed, and leaves everything as it was.
    void tryVariations(std::size_t number, u32 address) {
        Cpu& cpu = m_race.console().cpu;
        const Registers registers = cpu.regs;
        m_is_varying = true;
        cpu.mark();
        for (int i = 0; i < m_checks[number].variations; i++) {
            const u64 bad_conversions = cpu.bad_float_conversions;
            try {
                compare(number, address, &bad_conversions);
            } catch (const Fault&) {
                m_depth = 0;
                m_tallies[number].impossible++;
            }
            cpu.rewind();
            cpu.regs = registers;
        }
        m_is_varying = false;
    }

    // `bad_conversions` is set for a variation.
    void compare(std::size_t number, u32 address, const u64* bad_conversions) {
        const CallCheck& wanted = m_checks[number];
        Tally& tally = m_tallies[number];
        Console& console = m_race.console();
        GameMemory& memory = m_race.memory();
        const ConsoleFloats float_mode;
        RaceCopy& copy = copyAt(m_depth);
        memory.read(copy);
        copy.world.bugs = wanted.is_all_fixed ? OriginalBugs() : OriginalBugs::defaults(BugScope::IN_RACE);
        if (wanted.without) {
            copy.world.bugs.set(*wanted.without, false);
        }
        Call call(memory, copy.world, console.cpu.regs);
        const char* skipped = nullptr;
        try {
            if (bad_conversions != nullptr) {
                wanted.vary(call, m_random);
                memory.write(copy);
                call.writeLoose();
            }
            wanted.ours(call);
        } catch (const Call::Skipped& reason) {
            skipped = reason.why;
        }
        m_depth++;
        console.runWrapped(address);
        m_depth--;
        if (skipped != nullptr) {
            tally.skipped[skipped]++;
            return;
        }
        if (bad_conversions != nullptr) {
            if (console.cpu.bad_float_conversions != *bad_conversions) {
                tally.impossible++;
                return;
            }
            tally.variations++;
        }
        std::vector<Difference> differences = memory.compare(copy);
        const std::vector<Difference> loose = call.compareLoose();
        differences.insert(differences.end(), loose.begin(), loose.end());
        const std::size_t expected = std::erase_if(differences, [&](const Difference& difference) {
            return std::ranges::any_of(wanted.may_differ, [&](const std::string& text) { return difference.member.find(text) != std::string::npos; });
        });
        tally.switched += expected > 0 ? 1 : 0;
        if (!differences.empty()) {
            tally.different++;
            std::set<std::string> kinds;
            for (const Difference& difference : differences) {
                kinds.insert(kindOf(difference.member));
            }
            for (const std::string& kind : kinds) {
                tally.members[kind]++;
            }
            if (static_cast<int>(tally.shown.size()) < MOST_SHOWN) {
                tally.shown.push_back(describe(differences, tally, bad_conversions != nullptr));
            }
        }
    }

    std::string describe(const std::vector<Difference>& differences, const Tally& tally, bool is_variation) const {
        std::string text = std::format("    race \"{}\" after {:.2f} s, call {}{}: {} members differ\n", m_race.setup().name, m_race.raceSeconds(), tally.calls,
                                       is_variation ? ", a variation" : "", differences.size());
        for (std::size_t i = 0; i < std::min(differences.size(), MOST_MEMBERS); i++) {
            text += std::format("      {}: original {}, ours {}\n", differences[i].member, differences[i].original, differences[i].ours);
        }
        return text;
    }

    // A function can call another one that is compared too; each level needs its own.
    RaceCopy& copyAt(std::size_t depth) {
        while (m_copies.size() <= depth) {
            m_copies.push_back(m_race.memory().makeCopy());
        }
        return m_copies[depth];
    }

    OriginalRace& m_race;
    const std::vector<CallCheck>& m_checks;
    std::vector<Tally> m_tallies;
    std::deque<RaceCopy> m_copies;
    std::size_t m_depth = 0;
    bool m_is_varying = false;
    Random m_random;
};

std::span<const RaceSetup> standardRaces() {
    static const RaceSetup RACES[] = {
        {.name = "steady", .track = 0, .level = RaceLevel::LEVEL_1, .bike = 0, .driver = Driver::STEADY, .seed = 1},
        {.name = "wild", .track = 5, .level = RaceLevel::LEVEL_2, .bike = 3, .driver = Driver::WILD, .seed = 2},
        {.name = "wild, fast", .track = 11, .level = RaceLevel::LEVEL_5, .bike = 9, .driver = Driver::WILD, .seed = 3},
        {.name = "wild cruiser", .track = 17, .level = RaceLevel::LEVEL_3, .bike = 17, .driver = Driver::WILD, .seed = 4, .frames_per_second = 20},
        {.name = "dawdler", .track = 21, .level = RaceLevel::LEVEL_4, .bike = 14, .driver = Driver::DAWDLER, .seed = 5},
        {.name = "visitor", .track = 16, .level = RaceLevel::LEVEL_1, .bike = 1, .driver = Driver::VISITOR, .seed = 6},
        {.name = "scooters, 60 steps", .track = 30, .level = RaceLevel::SCOOTER, .bike = 23, .driver = Driver::WILD, .seed = 7, .frames_per_second = 60},
        {.name = "insanity, with traffic", .track = 35, .level = RaceLevel::INSANITY, .bike = 25, .traffic_per_km = 5, .people_per_km = 2, .driver = Driver::WILD, .seed = 8},
    };
    return RACES;
}

std::shared_ptr<const OriginalGame> originalGameForTests() {
    const std::string elf = TEST_ELF;
    const std::string names = TEST_NAMES;
    const std::string rom = TEST_ROM;
    for (const std::string& path : {elf, names, rom}) {
        std::FILE* const file = path.empty() ? nullptr : std::fopen(path.c_str(), "rb");
        if (file == nullptr) {
            return nullptr;
        }
        std::fclose(file);
    }
    return loadOriginalGame(elf, names, rom);
}

int runCallTest(const char* name, const std::vector<CallCheck>& checks, std::span<const RaceSetup> races) {
    using Clock = std::chrono::steady_clock;
    constexpr unsigned MOST_THREADS = 8;
    const Clock::time_point start = Clock::now();
    std::vector<Tally> total(checks.size());
    std::atomic<std::size_t> next_race = 0;
    std::atomic<bool> has_failed = false;
    std::mutex mutex;
    try {
        const std::shared_ptr<const OriginalGame> game = originalGameForTests();
        if (!game) {
            std::printf("%s skipped: no ROM\n", name);
            return 0;
        }
        const auto run_races = [&] {
            for (std::size_t i = next_race++; i < races.size(); i = next_race++) {
                OriginalRace race(*game, races[i]);
                CallTester tester(race, checks);
                try {
                    race.start();
                    while (race.step()) {
                    }
                } catch (const std::exception& error) {
                    has_failed = true;
                    const std::scoped_lock lock(mutex);
                    std::printf("race \"%s\" stopped after %.2f s: %s\n%s", races[i].name.c_str(), race.raceSeconds(), error.what(),
                                race.console().crashReport().c_str());
                }
                const std::scoped_lock lock(mutex);
                for (std::size_t j = 0; j < checks.size(); j++) {
                    const Tally& tally = tester.tallies()[j];
                    total[j].calls += tally.calls;
                    total[j].variations += tally.variations;
                    total[j].different += tally.different;
                    total[j].switched += tally.switched;
                    total[j].impossible += tally.impossible;
                    for (const auto& [why, count] : tally.skipped) {
                        total[j].skipped[why] += count;
                    }
                    for (const auto& [member, count] : tally.members) {
                        total[j].members[member] += count;
                    }
                    total[j].shown.insert(total[j].shown.end(), tally.shown.begin(), tally.shown.end());
                }
            }
        };
        std::vector<std::jthread> threads;
        for (unsigned i = 0; i < std::min<std::size_t>(MOST_THREADS, races.size()); i++) {
            threads.emplace_back(run_races);
        }
        threads.clear();  // waits for them
    } catch (const std::exception& error) {
        std::printf("%s FAILED: %s\n", name, error.what());
        return 1;
    }
    for (std::size_t i = 0; i < checks.size(); i++) {
        const Tally& tally = total[i];
        std::printf("%-32s %8lld calls, %8lld variations: %lld differences", checks[i].function, tally.calls, tally.variations, tally.different);
        if (checks[i].only_every > 1) {
            std::printf(" (compared one of %d)", checks[i].only_every);
        }
        if (checks[i].without) {
            std::printf(" (without %s: %lld calls changed)", settingName(*checks[i].without).c_str(), tally.switched);
            has_failed = has_failed || (tally.switched == 0 && !checks[i].may_differ.empty());
        }
        if (tally.impossible > 0) {
            std::printf(" (%lld variations would stop the console)", tally.impossible);
        }
        for (const auto& [why, count] : tally.skipped) {
            std::printf(" (%lld skipped: %s)", count, why.c_str());
        }
        std::printf("\n");
        for (std::size_t j = 0; j < std::min<std::size_t>(tally.shown.size(), MOST_SHOWN); j++) {
            std::printf("%s", tally.shown[j].c_str());
        }
        if (tally.different > 0) {
            has_failed = true;
            std::printf("    all members that differ, and in how many calls:\n");
            for (const auto& [member, count] : tally.members) {
                std::printf("      %8lld %s\n", count, member.c_str());
            }
        }
        if (tally.calls < checks[i].least_calls) {
            std::printf("    called too seldom to say anything\n");
            has_failed = true;
        }
    }
    const double seconds = std::chrono::duration<double>(Clock::now() - start).count();
    std::printf("%s: %zu races in %.1f s\n%s %s\n", name, races.size(), seconds, name, has_failed ? "FAILED" : "passed");
    return has_failed ? 1 : 0;
}
