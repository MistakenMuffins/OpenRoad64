// Compares who is put where in the scene with the original's: every bike, rider and shadow that it shows,
// their rotation and level of detail, and the skid marks. Their poses are compared in tests/animation.
#include <array>
#include <cstdio>
#include <mutex>
#include <optional>
#include <thread>

#include "../assets/read_file.hpp"
#include "../check_test.hpp"
#include "../original/calls.hpp"
#include "assets/asset_names.hpp"
#include "game/core/float_mode.hpp"
#include "race_view/figures.hpp"
#include "race_view/race_view.hpp"

namespace {

// Offsets in the decomp's src/gfx/model.h and src/world/decal.h.
constexpr u32 INST_LOD = 0x44, NODE_FLAGS = 0xA, NODE_XFORM = 0xC, XFORM_ROTATION = 0xC;
constexpr u32 DECAL_PLACE = 4, DECAL_NEXT = 0x2C;

struct Tally {
    int bikes = 0, riders = 0, shadows = 0, marks = 0;
    int wrong_level = 0, wrong_rotation = 0, missing = 0, marks_missing = 0;
    std::array<int, 3> levels{};
};

// Nothing is drawn here: every model only gets a number to know it by.
UploadedAssets numbered(const Assets& assets) {
    UploadedAssets uploaded;
    std::uint32_t number = 0;
    for (const auto& entry : assets.models) {
        uploaded.models.emplace(entry.id, ModelId{number++, 1});
    }
    uploaded.skins.resize(SKIN_COUNT);
    return uploaded;
}

class SceneWatch {
public:
    SceneWatch(OriginalRace& race, const Assets& assets, const UploadedAssets& uploaded)
        : m_race(race), m_uploaded(uploaded), m_copy(race.memory().makeCopy()), m_show(assets, uploaded) {
        m_views.emplace_back(RiderId{0, 1});
        cpu().setProbe(at("RR_cameraUpdateDirs"), [this] { takeCamera(); });
    }

    void step() {
        const ConsoleFloats float_mode;
        GameMemory& memory = m_race.memory();
        memory.read(m_copy);
        m_show.step(m_copy.world);
        const float step_seconds = 1.0f / 30;
        RaceView& view = m_views[0];
        view.camera = m_camera;
        // The camera that goes round somebody who fell turns by the original's own clock.
        view.step(m_show, number("g_state_time"), {memory.map(), m_copy.world.content.ride_tuning.surfaces}, m_look.bugs, step_seconds);
        const bool is_same_camera = view.camera.mode == m_camera.mode && !m_show.riders[0].jumped;
        m_show.draw(1, step_seconds, m_look, m_views);
        if (is_same_camera) {
            compareAll();
        }
    }

    // Now and then, as the original only has the newest ones. They are 0.72 m apart in both, but ours go on from the
    // last one, where the original begins anew in each frame: so there may be that much between them.
    void compareMarks() {
        for (u32 mark = cpu().read32(at("g_decals")); mark != 0; mark = cpu().read32(mark + DECAL_NEXT)) {
            const Vec3f place = {cpu().readFloat(mark + DECAL_PLACE), cpu().readFloat(mark + DECAL_PLACE + 4), cpu().readFloat(mark + DECAL_PLACE + 8)};
            float nearest = 1e6f;
            for (const SkidMark& ours : m_show.marks().all()) {
                nearest = std::min(nearest, RR_vec3Distance(ours.place, place));
            }
            tally.marks++;
            tally.marks_missing += nearest > 0.73f;
        }
    }

    Tally tally;

private:
    Cpu& cpu() { return m_race.console().cpu; }
    u32 at(const char* name) { return m_race.memory().global(name); }
    float number(const char* name) { return cpu().readFloat(at(name)); }
    Quat quat(u32 address) {
        return {cpu().readFloat(address), cpu().readFloat(address + 4), cpu().readFloat(address + 8), cpu().readFloat(address + 12)};
    }

    void takeCamera() {
        m_camera.mode = static_cast<CameraMode>(cpu().read32(at("g_camera_mode")) - 1);
        m_camera.distance_normal = {number("g_camera_ahead_normal"), number("g_camera_back_normal")};
        m_camera.distance = {number("g_camera_ahead"), number("g_camera_back")};
        m_camera.eye_rotation = quat(at("g_camera_eye_rots"));
        m_camera.look_rotation = quat(at("g_camera_look_rots"));
        m_camera.raise = number("g_camera_raise");
        m_camera.back_scale = number("g_camera_back_scales");
    }

    // With all four signs turned round, a rotation is still the same; mixing two steps can do that.
    static bool isSame(const Quat& a, const Quat& b) {
        return (a.x == b.x && a.y == b.y && a.z == b.z && a.w == b.w) || (a.x == -b.x && a.y == -b.y && a.z == -b.z && a.w == -b.w);
    }

    // Everybody's models can be the same, so they are told apart by their place.
    const Instance* find(const TextId& model, const Vec3f& place) const {
        const ModelId id = m_uploaded.model(model);
        for (const Instance& instance : m_scene->instances) {
            if (instance.model == id && instance.position.x == place.x && instance.position.y == place.y) {
                return &instance;
            }
        }
        return nullptr;
    }

    void compare(const Instance* ours, u32 model, int level) {
        if (ours == nullptr) {
            tally.missing++;
            return;
        }
        tally.wrong_rotation += !isSame(ours->rotation, quat(cpu().read32(model + NODE_XFORM) + XFORM_ROTATION));
        if (level >= 0) {
            tally.levels[static_cast<std::size_t>(level)]++;
            tally.wrong_level += ours->level != level;
        }
    }

    void compareAll() {
        m_scene = m_views[0].toView(m_scene_around).only_here;
        for (const char* list : {"g_bike_insts", "g_rider_insts"}) {
            const bool is_bike = list[2] == 'b';
            for (u32 inst = cpu().read32(at(list)); inst != 0; inst = cpu().read32(inst + at::Inst::next.offset)) {
                const u32 model = cpu().read32(inst + at::Inst::model.offset);
                const u32 index = cpu().read32(inst + at::Inst::index.offset);
                const ShownRider* const rider = findRider(m_show.riders, {index, 1});
                if ((cpu().read16(model + NODE_FLAGS) & 1) != 0 || rider == nullptr) {
                    continue;  // out of sight
                }
                const int level = cpu().read16(inst + INST_LOD);
                if (is_bike) {
                    tally.bikes++;
                    compare(find(bikeModel(rider->bike), rider->now.bike_place), model, level);
                    if (const Instance* const shadow = find(baseId(MODEL_SHADOW_BIKE), rider->now.rear.place)) {
                        tally.shadows++;
                        compare(shadow, cpu().read32(at("g_bike_shadows") + index * 4), -1);
                    }
                } else {
                    tally.riders++;
                    compare(find(riderModel(rider->now.rider.seat, rider->figure), rider->now.rider_place), model, level);
                }
            }
        }
    }

    OriginalRace& m_race;
    const UploadedAssets& m_uploaded;
    RaceCopy m_copy;
    RaceShow m_show;
    std::vector<RaceView> m_views;
    RaceLook m_look;
    RaceCamera m_camera;
    Scene m_scene_around;
    const Scene* m_scene = nullptr;
};

}  // namespace

int main() {
    const std::shared_ptr<const OriginalGame> game = originalGameForTests();
    if (!game) {
        std::printf("skipped: no ROM\n");
        return 0;
    }
    const std::optional<Assets> assets = loadAssets(readWholeFile(game->rom_path));
    if (!assets) {
        return 1;
    }
    const UploadedAssets uploaded = numbered(*assets);
    Tally all;
    std::mutex mutex;
    std::vector<std::thread> threads;
    for (const RaceSetup& setup : standardRaces()) {
        threads.emplace_back([&] {
            OriginalRace race(*game, setup);
            race.start();
            SceneWatch watch(race, *assets, uploaded);
            for (int frame = 0; race.step(); frame++) {
                watch.step();
                if (frame % 30 == 0) {
                    watch.compareMarks();
                }
            }
            const std::scoped_lock lock(mutex);
            const Tally& tally = watch.tally;
            std::printf("  %-24s %6d bikes, %6d riders, %6d shadows, %4d marks; wrong: %d levels, %d rotations, %d missing, %d marks\n", setup.name.c_str(),
                        tally.bikes, tally.riders, tally.shadows, tally.marks, tally.wrong_level, tally.wrong_rotation, tally.missing, tally.marks_missing);
            all.bikes += tally.bikes;
            all.riders += tally.riders;
            all.shadows += tally.shadows;
            all.marks += tally.marks;
            all.wrong_level += tally.wrong_level;
            all.wrong_rotation += tally.wrong_rotation;
            all.missing += tally.missing;
            all.marks_missing += tally.marks_missing;
            for (std::size_t i = 0; i < all.levels.size(); i++) {
                all.levels[i] += tally.levels[i];
            }
        });
    }
    for (std::thread& thread : threads) {
        thread.join();
    }
    std::printf("  levels of detail: %d, %d, %d\n", all.levels[0], all.levels[1], all.levels[2]);
    expect(all.bikes > 1000 && all.riders > 1000 && all.shadows > 1000 && all.missing == 0, "everybody that the original shows is there, in the same place");
    expect(all.wrong_rotation == 0, "turned the same way to the last bit, and so are the shadows");
    expect(all.wrong_level == 0 && all.levels[0] > 0 && all.levels[1] > 0 && all.levels[2] > 0, "with the same level of detail");
    expect(all.marks > 0 && all.marks_missing == 0, "skid marks are where the original's are");
    return finishTest("original_scene_test");
}
