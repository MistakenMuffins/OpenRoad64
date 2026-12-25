// Compares our camera with the original's, bit for bit, while the original's races run. Ours goes on by
// itself: from the original it only gets the race, and which mode somebody wants.
#include <array>
#include <bit>
#include <cstdio>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>

#include "../check_test.hpp"
#include "../original/calls.hpp"
#include "game/core/float_mode.hpp"
#include "race_view/race_camera.hpp"

namespace {

constexpr u32 CAMERA_MODES = 10;  // the original has a mode 0 that does nothing; ours follow in the same order
constexpr u32 RACER_VIEW = 0x8;
constexpr u32 INFO_NEAREST = 0x28, INFO_NEAREST_GAP = 0x34, INFO_RACING = 0x48;  // see race.h in the decomp

struct Tally {
    std::array<int, CAMERA_MODES> frames{};
    int put_back = 0;
    int raised = 0, pulled_in = 0;
    int same = 0, different = 0;
};

bool isSame(float a, float b) { return std::bit_cast<u32>(a) == std::bit_cast<u32>(b); }

class CameraWatch {
public:
    CameraWatch(OriginalRace& race, bool changes_modes) : m_race(race), m_changes_modes(changes_modes), m_copy(race.memory().makeCopy()) {
        cpu().setProbe(at("RR_cameraUpdateDirs"), [this] { runOurs(); });
        cpu().setProbe(at("RR_worldSetOrigin"), [this] { compare(); });
        // It often finds that it can't yet. Only when it goes on to place the bike, the camera moves too.
        cpu().setProbe(at("RR_racerPutBack"), [this] {
            m_may_be_put_back = static_cast<s32>(cpu().read32(static_cast<u32>(cpu().regs.gpr[4]) + RACER_VIEW)) == 0;
        });
        // The heading of the road there. The bike's own one is up to 0.0005 radians off afterwards.
        cpu().setProbe(at("RR_bikePlace"), [this] {
            const auto& registers = cpu().regs.gpr;
            if (static_cast<u32>(registers[4]) == cpu().read32(m_race.memory().racerAddress(0) + at::Racer::bike.offset)) {
                m_heading = std::bit_cast<float>(static_cast<u32>(registers[6]));
                m_was_put_back = m_was_put_back || std::exchange(m_may_be_put_back, false);
            }
        });
    }

    Tally tally;

private:
    Cpu& cpu() { return m_race.console().cpu; }
    u32 at(const char* name) { return m_race.memory().global(name); }
    float number(const char* name) { return cpu().readFloat(at(name)); }
    Vec3f vec3(u32 address) { return {cpu().readFloat(address), cpu().readFloat(address + 4), cpu().readFloat(address + 8)}; }
    Quat quat(const char* name) {
        const u32 address = at(name);
        const Vec3f v = vec3(address);
        return {v.x, v.y, v.z, cpu().readFloat(address + 12)};
    }

    void takeState() {
        m_camera.distance_normal = {number("g_camera_ahead_normal"), number("g_camera_back_normal")};
        m_camera.distance = {number("g_camera_ahead"), number("g_camera_back")};
        m_camera.eye_rotation = quat("g_camera_eye_rots");
        m_camera.look_rotation = quat("g_camera_look_rots");
        m_camera.raise = number("g_camera_raise");
        m_camera.back_scale = number("g_camera_back_scales");
    }

    // A player who plays with his camera, and somebody who changes the mode.
    void changeCamera() {
        if (m_frame % 45 == 0) {
            const u32 mode = 1 + static_cast<u32>(RR_randI(m_random, CAMERA_MODES - 1));
            cpu().write32(at("g_camera_mode"), mode);
        }
        if (m_frame % 60 == 0) {
            cpu().writeFloat(at("s_camera_zooms"), 0.5f + RR_rand01(m_random));
            const float pitch = 0.04f + RR_randF(m_random, 0.6f);
            cpu().writeFloat(at("g_camera_pitches"), pitch);
            cpu().writeFloat(at("s_camera_pitch_changes"), pitch - 0.3f);
        }
    }

    void runOurs() {
        if (cpu().regs.gpr[4] != 0) {
            return;
        }
        m_frame++;
        m_may_be_put_back = false;
        if (m_changes_modes) {
            changeCamera();
        }
        const ConsoleFloats float_mode;
        GameMemory& memory = m_race.memory();
        memory.read(m_copy);
        const World& world = m_copy.world;
        const u32 mode = cpu().read32(at("g_camera_mode"));
        const u32 racer = cpu().read32(at("g_view_racer"));
        const RiderSight rider = riderSightOf(world, *world.riders.find(memory.riderAt(memory.racerAddress(static_cast<int>(racer)))));
        if (m_frame == 1) {
            takeState();
        }
        if (m_was_put_back) {
            tally.put_back++;
            putCameraBehind(m_camera, rider, m_heading);
            m_was_put_back = false;
        }
        m_camera.mode = static_cast<CameraMode>(mode - 1);
        m_camera.zoom = number("s_camera_zooms");
        m_camera.pitch = number("g_camera_pitches");
        m_camera.pitch_change = number("s_camera_pitch_changes");

        RiderSight watched = rider;
        if (m_camera.mode == CameraMode::ORBIT_FAST) {
            for (int i = 0; i < static_cast<int>(cpu().read32(at("g_racer_count"))); i++) {
                const u32 info = infoOf(memory.racerAddress(i));
                if (cpu().read16(info + INFO_RACING) != 0 || cpu().read16(info + at::RacerInfo::finished.offset) != 0) {
                    watched = riderSightOf(world, *world.riders.find(memory.riderAt(memory.racerAddress(i))));
                    break;
                }
            }
        }
        CameraSight sight = {rider, watched, {}, 0, vec3(at("g_pack_center")), number("g_state_time"), 1};
        const u32 info = infoOf(memory.racerAddress(static_cast<int>(racer)));
        sight.nearest_gap = cpu().readFloat(info + INFO_NEAREST_GAP);
        if (const Rider* const nearest = world.riders.find(memory.riderAt(cpu().read32(info + INFO_NEAREST)))) {
            sight.nearest = nearest->body.body.pos;
        }
        RR_cameraUpdateDirs(m_camera, sight);
        const Ground ground = {memory.map(), world.content.ride_tuning.surfaces};
        m_ours = RR_cameraUpdate(m_camera, sight, ground, OriginalBugs::defaults(BugScope::LOOK_ONLY));
        tally.frames[mode % CAMERA_MODES]++;
        tally.raised += m_camera.raise > 0.1f;
        tally.pulled_in += m_camera.back_scale < 1;
    }

    u32 infoOf(u32 racer) { return cpu().read32(racer + at::Racer::info.offset); }

    // The original is about to count from another place: until now, all is in the world's coordinates.
    void compare() {
        if (!m_ours) {
            return;
        }
        const auto& registers = cpu().regs.gpr;
        const CameraPlace original = {vec3(static_cast<u32>(registers[4])), vec3(static_cast<u32>(registers[5])), vec3(at("s_camera_up_leaning"))};
        const float pairs[][2] = {{original.eye.x, m_ours->eye.x},       {original.eye.y, m_ours->eye.y},       {original.eye.z, m_ours->eye.z},
                                  {original.target.x, m_ours->target.x}, {original.target.y, m_ours->target.y}, {original.target.z, m_ours->target.z},
                                  {original.up.x, m_ours->up.x},         {original.up.y, m_ours->up.y},         {original.up.z, m_ours->up.z}};
        bool is_same = true;
        for (const auto& pair : pairs) {
            is_same = is_same && isSame(pair[0], pair[1]);
        }
        (is_same ? tally.same : tally.different)++;
        if (!is_same && tally.different <= 2) {
            std::printf("      %s, frame %d, mode %d:\n", m_race.setup().name.c_str(), m_frame, static_cast<int>(m_camera.mode) + 1);
            for (const auto& pair : pairs) {
                std::printf("        %.9g  %.9g\n", pair[0], pair[1]);
            }
        }
        m_ours.reset();
    }

    OriginalRace& m_race;
    bool m_changes_modes;
    RaceCopy m_copy;
    RaceCamera m_camera;
    std::optional<CameraPlace> m_ours;
    bool m_may_be_put_back = false, m_was_put_back = false;
    float m_heading = 0;
    int m_frame = 0;
    Random m_random{77};
};

}  // namespace

int main() {
    const std::shared_ptr<const OriginalGame> game = originalGameForTests();
    if (!game) {
        std::printf("skipped: no ROM\n");
        return 0;
    }
    const std::span<const RaceSetup> races = standardRaces();
    Tally all;
    std::mutex mutex;
    std::vector<std::thread> threads;
    for (std::size_t i = 0; i < races.size(); i++) {
        threads.emplace_back([&, i] {
            OriginalRace race(*game, races[i]);
            race.start();
            CameraWatch watch(race, i % 2 == 1);
            while (race.step()) {
            }
            const std::scoped_lock lock(mutex);
            const Tally& tally = watch.tally;
            std::printf("  %-26s %5d the same, %d different\n", races[i].name.c_str(), tally.same, tally.different);
            for (std::size_t mode = 0; mode < CAMERA_MODES; mode++) {
                all.frames[mode] += tally.frames[mode];
            }
            all.put_back += tally.put_back;
            all.raised += tally.raised;
            all.pulled_in += tally.pulled_in;
            all.same += tally.same;
            all.different += tally.different;
        });
    }
    for (std::thread& thread : threads) {
        thread.join();
    }
    std::printf("  frames by mode:");
    bool has_all_modes = true;
    for (std::size_t mode = 1; mode < CAMERA_MODES; mode++) {
        std::printf(" %d", all.frames[mode]);
        has_all_modes = has_all_modes && all.frames[mode] > 0;
    }
    std::printf("; put back %d times, raised in %d frames, pulled in in %d\n", all.put_back, all.raised, all.pulled_in);
    expect(all.different == 0 && all.same > 0, "the camera is where the original's is, bit for bit");
    expect(has_all_modes, "every mode was there");
    expect(all.put_back > 0 && all.raised > 0 && all.pulled_in > 0, "and being put back, raised and pulled in");
    return finishTest("original_camera_test");
}
