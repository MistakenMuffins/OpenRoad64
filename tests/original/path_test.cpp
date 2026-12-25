// Loads every track in the original and compares its path with ours: the nodes, the riders' line, the lengths,
// the junctions, the signs and the obstacles beside it. Then both look for places on it. Every bit has to be the same.
#include <algorithm>
#include <atomic>
#include <bit>
#include <cstdio>
#include <format>
#include <mutex>
#include <optional>
#include <thread>

#include "assets/asset_names.hpp"
#include "calls.hpp"
#include "game/core/float_mode.hpp"
#include "game/race/rules.hpp"

namespace {

bool isSame(float a, float b) { return std::bit_cast<u32>(a) == std::bit_cast<u32>(b); }

class PathCheck {
public:
    // `seed` is for choosing the obstacles; without it, whatever the original has then.
    PathCheck(const OriginalGame& game, int track, GameMode mode, std::optional<u32> seed = {})
        : m_race(game, {.name = "path", .track = track, .mode = mode, .riders = 2, .police = 0}), m_cpu(m_race.console().cpu), m_mode(mode) {
        const TrackKind* const kind = game.content.tracks.find(baseId(AssetKind::TRACK, track));
        m_path = kind != nullptr ? kind->path : nullptr;
        m_random.seed = static_cast<u32>(track) + 1;
        m_cpu.setProbe(global("RR_obstaclesBuild"), [this, seed] {
            if (seed) {
                m_cpu.write32(global("s_rand_seed"), *seed);
            }
            m_obstacle_random.seed = m_cpu.read32(global("s_rand_seed"));
        });
    }

    // Only the choice of the obstacles, which changes from race to race.
    void runObstacles() {
        m_race.start();
        compareObstacles();
    }

    void run() {
        if (!m_path) {
            m_report += "      we find no way through it\n";
            m_differences++;
            return;
        }
        m_cpu.setProbe(global("RR_instAddSign"), [this] {
            m_signs.push_back({static_cast<u32>(m_cpu.regs.gpr[A0]), static_cast<int>(m_cpu.regs.gpr[A0 + 1])});
        });
        m_race.start();
        compareNodes();
        compareSegs();
        compareRace();
        compareTurns();
        compareSigns();
        compareObstacles();
        for (int i = 0; i < SEARCHES; i++) {
            searchPlace();
            moveAlong();
        }
    }
    int crossed() const { return m_crossed; }
    int leftOut() const { return m_left_out; }

    const std::string& report() const { return m_report; }
    int differences() const { return m_differences; }
    const TrackPath* path() const { return m_path.get(); }

private:
    struct Sign {
        u32 link;
        int kind;
    };

    static constexpr int SEARCHES = 1000;  // on each track

    // From somewhere near a random node, and across the path more or less.
    void searchPlace() {
        constexpr struct {
            const char* function;
            bool (*ours)(const TrackPath&, const Vec2f&, int&, float&, float&, Vec2f&, Vec2f&);
        } NODE_SEARCHES[] = {
            {"RR_pathNodesCross", RR_pathNodesCross},
            {"RR_pathNodesCrossAhead", RR_pathNodesCrossAhead},
            {"RR_pathNodesCrossBothWays", RR_pathNodesCrossBothWays},
            {"RR_pathNodesCrossFar", RR_pathNodesCrossFar},
        };
        const int node = 2 * RR_randI(m_random, m_path->lastCurve() / 2);
        const float spread = RR_randI(m_random, 3) == 0 ? 150.0f : 15.0f;
        const auto near = [&](float middle, float most) { return middle + RR_randF(m_random, 2 * most) - most; };
        Vec2f pos = RR_bezier2Point(m_path->nodeCurve(node), RR_rand01(m_random));
        pos = {near(pos.x, spread), near(pos.y, spread)};
        const Vec2f normal = RR_bezier2Normal(m_path->nodeCurve(node), 0.5f);
        const float turn = RR_randI(m_random, 4) == 0 ? 2.0f : 0.3f;
        const Vec2f dir = {near(normal.x, turn), near(normal.y, turn)};
        const int from = std::max(0, node - 2 * RR_randI(m_random, 4));
        for (const auto& search : NODE_SEARCHES) {
            if (search.ours == RR_pathNodesCrossBothWays && isBeforeStart(from)) {
                continue;
            }
            compareSearch(search.function, search.ours, false, pos, from, dir);
        }
        compareSearch("RR_pathCross", RR_pathCross, true, pos, from + RR_randI(m_random, 2), dir);
    }

    // Back from the first node of a path that isn't a circuit, the original reads whatever lies in the memory before
    // its list, and ours stays at the start. Nobody needs that in a race.
    bool isBeforeStart(int from) {
        const bool is_before = from == 0 && m_path->start == 0;
        m_left_out += is_before ? 1 : 0;
        return is_before;
    }

    template <typename Ours>
    void compareSearch(const char* function, Ours ours, bool has_racer, const Vec2f& pos, int from, const Vec2f& dir) {
        constexpr u32 POS = Console::SCRATCH, NUMBER = POS + 8, DIST = POS + 12, T = POS + 16, OUT = POS + 20, DIR = POS + 28;
        m_cpu.writeFloat(POS, pos.x);
        m_cpu.writeFloat(POS + 4, pos.y);
        m_cpu.write32(NUMBER, static_cast<u32>(from));
        for (u32 address = DIST; address < DIR; address += 4) {
            m_cpu.writeFloat(address, 0);
        }
        m_cpu.writeFloat(DIR, dir.x);
        m_cpu.writeFloat(DIR + 4, dir.y);
        Console& console = m_race.console();
        const u32 result = has_racer ? console.callInt(function, 0u, POS, NUMBER, DIST, T, OUT, DIR) : console.callInt(function, POS, NUMBER, DIST, T, OUT, DIR);
        const ConsoleFloats float_mode;
        int number = from;
        float dist = 0;
        float t = 0;
        Vec2f out;
        Vec2f our_dir = dir;
        const bool is_found = ours(*m_path, pos, number, dist, t, out, our_dir);
        const std::string name = std::format("{} from {} ", function, from);
        compareInt(name + "result", is_found, static_cast<int>(result));
        compareInt(name + "number", number, static_cast<int>(m_cpu.read32(NUMBER)));
        compare(name + "dist", dist, DIST);
        compare(name + "t", t, T);
        compare(name + "out", out, OUT);
        compare(name + "dir", our_dir, DIR);
        m_crossed += is_found ? 1 : 0;
    }

    void moveAlong() {
        constexpr u32 NODE = Console::SCRATCH, T = NODE + 4, PLACE = NODE + 8;
        Console& console = m_race.console();
        const ConsoleFloats float_mode;
        const int from = 2 * RR_randI(m_random, m_path->lastCurve() / 2 + 1);
        const float dist = RR_randF(m_random, 3000) - 1000;
        if (dist < 0 && isBeforeStart(from)) {
            return;
        }
        console.callInt("RR_pathPlaceAt", dist, m_cpu.read32(global("g_path_nodes")), from, NODE, T);
        int node = 0;
        float t = 0;
        RR_pathPlaceAt(*m_path, dist, from, node, t);
        compareInt(std::format("RR_pathPlaceAt {} from {}: node", dist, from), node, static_cast<int>(m_cpu.read32(NODE)));
        compare(std::format("RR_pathPlaceAt {} from {}: t", dist, from), t, T);
        compareInt("RR_pathNodeNext", RR_pathNodeNext(*m_path, from), static_cast<int>(console.callInt("RR_pathNodeNext", from)));
        compareInt("RR_pathNodePrev", RR_pathNodePrev(*m_path, from), static_cast<int>(console.callInt("RR_pathNodePrev", from)));
        const Vec2f near = RR_bezier2Point(m_path->nodeCurve(from), RR_randF(m_random, 1.4f) - 0.2f);
        const TrackPlace place = {near.x, near.y, RR_randF(m_random, 6.3f)};
        m_cpu.writeFloat(PLACE, place.x);
        m_cpu.writeFloat(PLACE + 4, place.y);
        m_cpu.writeFloat(PLACE + 8, place.heading);
        const float original_t = console.callFloat("RR_pathNodeT", PLACE, from);
        if (!isSame(original_t, RR_pathNodeT(*m_path, place, from))) {
            differ("RR_pathNodeT", std::to_string(original_t), std::to_string(RR_pathNodeT(*m_path, place, from)));
        }
        const float angle = RR_randF(m_random, 6.2f) - 3.1f;
        compareInt("RR_turnKind", static_cast<int>(RR_turnKind(angle)), static_cast<int>(console.callInt("RR_turnKind", angle)));
    }

    u32 global(const char* name) { return m_race.memory().global(name); }

    void compare(const std::string& what, float ours, u32 address) {
        const float original = m_cpu.readFloat(address);
        if (!isSame(original, ours)) {
            differ(what, std::format("{:.9g}", original), std::format("{:.9g}", ours));
        }
    }
    void compare(const std::string& what, const Vec2f& ours, u32 address) {
        compare(what + ".x", ours.x, address);
        compare(what + ".y", ours.y, address + 4);
    }
    void compare(const std::string& what, const Vec3f& ours, u32 address) {
        compare(what, Vec2f{ours.x, ours.y}, address);
        compare(what + ".z", ours.z, address + 8);
    }
    void compareInt(const std::string& what, int ours, int original) {
        if (original != ours) {
            differ(what, std::to_string(original), std::to_string(ours));
        }
    }
    void differ(const std::string& what, const std::string& original, const std::string& ours) {
        constexpr int MOST_SHOWN = 8;
        if (m_differences++ < MOST_SHOWN) {
            m_report += std::format("      {}: original {}, ours {}\n", what, original, ours);
        }
    }

    void compareNodes() {
        using namespace at::PathNode;
        const u32 nodes = m_cpu.read32(global("g_path_nodes"));
        const int count = static_cast<int>(m_cpu.read32(global("g_path_node_count")));
        compareInt("the number of nodes", m_path->nodeCount(), count);
        for (int i = 0; i < std::min(count, m_path->nodeCount()); i++) {
            const PathNode& ours = m_path->nodes[static_cast<std::size_t>(i)];
            const u32 node = nodes + static_cast<u32>(i) * SIZE;
            const std::string name = std::format("node {} of {} ", i, count);
            const auto compare_byte = [&](const Member<u8>& member, int value) { compareInt(name + member.name, value, m_cpu.read8(node + member.offset)); };
            compare_byte(type, static_cast<int>(ours.type));
            compare_byte(lanes, ours.lanes);
            compareInt(name + "flags", ours.flags, m_cpu.read16(node + flags.offset));
            compare_byte(left_width, ours.left_width);
            compare_byte(right_width, ours.right_width);
            // The original never sets these of the last three: they are whatever was in the memory.
            if (i < count - 3) {
                compare_byte(left_shoulder, ours.left_shoulder);
                compare_byte(right_shoulder, ours.right_shoulder);
            }
            compare(name + "pos", ours.pos, node + pos.offset);
        }
    }

    void compareSegs() {
        using namespace at::PathSeg;
        const u32 segs = m_cpu.read32(global("g_path_segs"));
        const int count = static_cast<int>(m_cpu.read32(global("g_path_seg_count")));
        compareInt("the number of segments", m_path->segCount(), count);
        compareInt("the segment of the start", m_path->start_seg, static_cast<int>(m_cpu.read32(global("s_path_start_seg"))));
        for (int i = 0; i < std::min(count, m_path->segCount()); i++) {
            const PathSeg& ours = m_path->segs[static_cast<std::size_t>(i)];
            const u32 seg = segs + static_cast<u32>(i) * SIZE;
            const std::string name = std::format("segment {} of {} ", i, count);
            compare(name + "a", ours.curve.a, seg + a.offset);
            compare(name + "b", ours.curve.b, seg + b.offset);
            compare(name + "c", ours.curve.c, seg + c.offset);
            compare(name + "t_min", ours.t_min, seg + t_min.offset);
            compare(name + "t_max", ours.t_max, seg + t_max.offset);
            compare(name + "bend_t", ours.bend_t, seg + bend_t.offset);
            compare(name + "radius", ours.radius, seg + radius.offset);
            compare(name + "mid", ours.mid, seg + mid.offset);
            compare(name + "normal", ours.normal, seg + normal.offset);
            compare(name + "slope_cos", ours.slope_cos, seg + slope_cos.offset);
            compare(name + "bank_sin", ours.bank_sin, seg + bank_sin.offset);
        }
    }

    void compareRace() {
        using namespace at::RaceState;
        const u32 race = global("g_race");
        const auto number = [&](const Member<s32>& member) { return static_cast<int>(m_cpu.read32(race + member.offset)); };
        compareInt("start", m_path->start, number(start));
        compareInt("end", m_path->end, number(end));
        compareInt("laps", lapsAfterFirst(*m_path, m_mode), number(laps));
        compare("finish_t", m_path->finish_t, race + finish_t.offset);
        compare("path_length", m_path->path_length, race + path_length.offset);
        compare("lap_length", m_path->lap_length, race + lap_length.offset);
        compare("finish_dist", finishDist(*m_path, m_mode), race + finish_dist.offset);
        compareInt("is_circuit", isCircuit(m_mode), m_cpu.read16(race + is_circuit.offset));
        compareInt("has_finish", hasFinish(m_mode), m_cpu.read16(race + has_finish.offset));
        compareInt("has_score", hasScore(m_mode), m_cpu.read16(race + has_score.offset));
    }

    void compareTurns() {
        const int count = static_cast<int>(m_cpu.read32(global("s_turn_count")));
        compareInt("the number of turns", static_cast<int>(m_path->turns.size()), count);
        for (std::size_t i = 0; i < std::min(m_path->turns.size(), static_cast<std::size_t>(count)); i++) {
            const Turn& ours = m_path->turns[i];
            const u32 offset = static_cast<u32>(i) * 4;
            compareInt(std::format("turn {} kind", i), static_cast<int>(ours.kind), static_cast<int>(m_cpu.read32(global("s_turn_kind") + offset)));
            compare(std::format("turn {} dist", i), ours.dist, global("s_turn_dist") + offset);
            compare(std::format("turn {} angle", i), ours.angle, global("s_turn_angle") + offset);
        }
    }

    void compareSigns() {
        compareInt("the number of signs", static_cast<int>(m_path->signs.size()), static_cast<int>(m_signs.size()));
        for (std::size_t i = 0; i < std::min(m_path->signs.size(), m_signs.size()); i++) {
            const TrackSign& ours = m_path->signs[i];
            const std::string name = std::format("sign {} ", i);
            compareInt(name + "kind", static_cast<int>(ours.kind), m_signs[i].kind);
            compare(name + "position", ours.position, m_signs[i].link + at::Link::pos.offset);
            const u32 rotation = m_signs[i].link + at::Link::rot.offset;
            compare(name + "rotation", Vec3f{ours.rotation.x, ours.rotation.y, ours.rotation.z}, rotation);
            compare(name + "rotation.w", ours.rotation.w, rotation + 12);
        }
    }

    // Both choose with the same random numbers.
    void compareObstacles() {
        using namespace at::Obstacle;
        const std::vector<Obstacle> ours = chooseObstacles(*m_path, m_obstacle_random);
        std::size_t count = 0;
        for (u32 address = m_cpu.read32(global("g_obstacles")); address != 0; address = m_cpu.read32(address + next.offset), count++) {
            const auto is_this = [&](const Obstacle& obstacle) {
                return isSame(obstacle.pos.x, m_cpu.readFloat(address)) && isSame(obstacle.pos.y, m_cpu.readFloat(address + 4)) &&
                       isSame(obstacle.radius, m_cpu.readFloat(address + radius.offset)) && isSame(obstacle.dist, m_cpu.readFloat(address + dist.offset));
            };
            if (count >= ours.size() || !is_this(ours[count])) {
                differ(std::format("obstacle {}", count), std::format("at {:.9g}", m_cpu.readFloat(address + dist.offset)), "another or none");
                return;
            }
        }
        compareInt("the number of obstacles", static_cast<int>(ours.size()), static_cast<int>(count));
    }

    OriginalRace m_race;
    Cpu& m_cpu;
    GameMode m_mode;
    std::shared_ptr<const TrackPath> m_path;
    std::vector<Sign> m_signs;
    std::string m_report;
    int m_differences = 0;
    int m_crossed = 0;
    int m_left_out = 0;
    Random m_random;
    Random m_obstacle_random;
};

struct Job {
    int track;
    GameMode mode;
};

// Whether there are too many obstacles, so that it depends on the random numbers which ones are known.
bool isChoice(const TrackPath& path) {
    constexpr u32 SEEDS = 50;
    const std::vector<Obstacle> first = chooseObstacles(path, {1});
    for (u32 seed = 2; seed <= SEEDS; seed++) {
        if (!std::ranges::equal(first, chooseObstacles(path, {seed}), {}, &Obstacle::dist, &Obstacle::dist)) {
            return true;
        }
    }
    return false;
}

// The tracks with more obstacles than there is room for, with many random numbers. Among them are some where the rest of the
// way has none, which is rare.
int compareChoices(const OriginalGame& game) {
    constexpr unsigned THREADS = 5;
    constexpr u32 SEEDS = 30;          // on each track
    constexpr u32 SEARCHED = 20000;
    constexpr int CUT_SHORT = 5;
    struct Choice {
        int track;
        u32 seed;
    };
    std::vector<Choice> choices;
    int tracks = 0, cut_short = 0;
    for (int track = 0; track < static_cast<int>(game.content.tracks.size()); track++) {
        const TrackKind* const kind = game.content.tracks.find(baseId(AssetKind::TRACK, track));
        if (kind == nullptr || !kind->path || !isChoice(*kind->path)) {
            continue;
        }
        tracks++;
        float last = 0;
        for (const Obstacle& obstacle : kind->path->found_obstacles) {
            last = std::max(last, obstacle.dist);
        }
        for (u32 seed = 1; seed <= SEEDS; seed++) {
            choices.push_back({track, seed * 0x9E3779B9});
        }
        int found = 0;
        for (u32 seed = 1; seed <= SEARCHED && found < CUT_SHORT; seed++) {
            if (chooseObstacles(*kind->path, {seed}).back().dist < last * 0.9f) {
                choices.push_back({track, seed});
                found++;
            }
        }
        cut_short += found;
    }
    std::atomic<std::size_t> next = 0;
    std::atomic<int> differences = 0;
    std::mutex mutex;
    std::vector<std::jthread> threads;
    for (unsigned i = 0; i < THREADS; i++) {
        threads.emplace_back([&] {
            for (std::size_t number = next++; number < choices.size(); number = next++) {
                PathCheck check(game, choices[number].track, GameMode::THRASH, choices[number].seed);
                std::string error;
                try {
                    check.runObstacles();
                } catch (const std::exception& stopped) {
                    error = std::format("      stopped: {}\n", stopped.what());
                }
                differences += check.differences() + (error.empty() ? 0 : 1);
                if (check.differences() > 0 || !error.empty()) {
                    const std::scoped_lock lock(mutex);
                    std::printf("track %d, obstacles with seed %u:\n%s%s", choices[number].track, choices[number].seed, check.report().c_str(), error.c_str());
                }
            }
        });
    }
    threads.clear();
    std::printf("%d tracks with more obstacles than there is room for, chosen %zu times (%d times the last part of the way has none): %d differences\n", tracks, choices.size(),
                cut_short, differences.load());
    return differences;
}

}  // namespace

int main() {
    constexpr unsigned THREADS = 5;
    constexpr GameMode CIRCUIT_MODES[] = {GameMode::ONE_LAP, GameMode::THREE_LAPS, GameMode::SEVEN_LAPS, GameMode::DEATHMATCH};
    const std::shared_ptr<const OriginalGame> game = originalGameForTests();
    if (!game) {
        std::puts("path_test skipped: no ROM");
        return 0;
    }
    std::vector<Job> jobs;
    int circuits = 0;
    for (int track = 0; track < static_cast<int>(game->content.tracks.size()); track++) {
        const TrackKind* const kind = game->content.tracks.find(baseId(AssetKind::TRACK, track));
        if (kind != nullptr && kind->path && kind->path->start != 0) {
            jobs.push_back({track, CIRCUIT_MODES[circuits++ % std::size(CIRCUIT_MODES)]});
        } else {
            jobs.push_back({track, GameMode::THRASH});
        }
    }
    std::atomic<std::size_t> next = 0;
    std::atomic<int> differences = 0;
    std::atomic<int> nodes = 0, segs = 0, turns = 0, signs = 0, obstacles = 0, crossed = 0, left_out = 0;
    std::mutex mutex;
    const auto work = [&] {
        for (std::size_t i = next++; i < jobs.size(); i = next++) {
            PathCheck check(*game, jobs[i].track, jobs[i].mode);
            std::string error;
            try {
                check.run();
            } catch (const std::exception& stopped) {
                error = std::format("      stopped: {}\n", stopped.what());
            }
            if (check.path() != nullptr) {
                nodes += check.path()->nodeCount();
                segs += check.path()->segCount();
                turns += static_cast<int>(check.path()->turns.size());
                signs += static_cast<int>(check.path()->signs.size());
                obstacles += static_cast<int>(check.path()->found_obstacles.size());
            }
            crossed += check.crossed();
            left_out += check.leftOut();
            const std::scoped_lock lock(mutex);
            differences += check.differences() + (error.empty() ? 0 : 1);
            if (check.differences() > 0 || !error.empty()) {
                std::printf("track %d, mode %d: %d differences\n%s%s", jobs[i].track, static_cast<int>(jobs[i].mode), check.differences(), check.report().c_str(), error.c_str());
            }
        }
    };
    {
        std::vector<std::jthread> threads;
        for (unsigned i = 0; i < THREADS; i++) {
            threads.emplace_back(work);
        }
    }
    std::printf("%zu tracks (%d circuits) with %d nodes, %d segments, %d turns, %d signs and %d obstacles found, %d places found (%d searches left out: before the start): %d differences\n", jobs.size(), circuits, nodes.load(),
                segs.load(), turns.load(), signs.load(), obstacles.load(), crossed.load(), left_out.load(), differences.load());
    differences += compareChoices(*game);
    std::printf("path_test %s\n", differences == 0 ? "passed" : "FAILED");
    return differences == 0 ? 0 : 1;
}
