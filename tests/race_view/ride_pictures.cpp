// Not a test: a race that only our own code moves, for us to look at. Nothing of the original runs here.
//
//     ride_pictures [jump] ROM log                                      what happens when
//     ride_pictures [jump] ROM FOLDER NAME FIRST COUNT EVERY [RIDER]    a sheet of COUNT pictures, one after each EVERY steps
//
// Everybody follows the road with roadInput(); the player, rider 0, leaves it on purpose after 12 seconds. With jump they ride
// on Bumps N Jumps instead, on the bikes of level 1, and he stays on the road. The race is always the same one, so the log
// says which steps are worth a picture. Steps count from the grid on, as many a second as RaceRules says.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <format>
#include <string>

#include "../render/real_assets.hpp"
#include "../render/render_test_tools.hpp"
#include "../road_input.hpp"
#include "assets/asset_names.hpp"
#include "game/race/race_content.hpp"
#include "game/race/race_step.hpp"
#include "game/riders/figure.hpp"
#include "race_view/race_view.hpp"

namespace {

constexpr int WIDTH = 960, HEIGHT = 540;  // of one picture
constexpr int ACROSS = 2;
constexpr int RIDERS = 8;
constexpr int LOG_SECONDS = 60;

class ScriptedRace {
public:
    ScriptedRace(const Assets& assets, bool jumps) : m_map(assets.world), m_inputs(RIDERS), m_jumps(jumps) {
        world.content = raceContent(assets);
        world.rules.level = jumps ? RaceLevel::LEVEL_1 : RaceLevel::LEVEL_3;
        world.random.seed = 64;
        constexpr const char* BIKES[] = {"base:bike_dumoto_750", "base:bike_firecracker_700", "base:bike_rattler_950", "base:bike_dumoto_600"};
        constexpr const char* FIRST_BIKE = "base:bike_dumoto_500";
        std::vector<NewRider> riders;
        for (int i = 0; i < RIDERS; i++) {
            const bool is_cruiser = i % 4 == 2;
            riders.push_back({std::format("Rider {}", i), *TextId::parse(jumps ? FIRST_BIKE : BIKES[i % 4]), i == 0 ? RiderControl::PLAYER : RiderControl::COMPUTER,
                              originalFigure((is_cruiser ? 20 : 0) + i)});
        }
        if (!startRace(world, baseId(jumps ? TRACK_BUMPS_N_JUMPS : TRACK_BAYSIDE), riders)) {
            std::puts("the race doesn't start");
            std::exit(1);
        }
    }

    void step() {
        for (auto [id, rider] : world.riders) {
            m_inputs[id.index] = roadInput(world, rider, wantedOffset(static_cast<int>(id.index)));
        }
        events.clear();
        stepRace(world, m_map, m_inputs, events);
    }

    World world;
    std::vector<RideEvent> events;

private:
    // The player swings from side to side, and leaves the road once, for a crash.
    float wantedOffset(int rider) const {
        const float time = static_cast<float>(world.step) * world.rules.stepSeconds();
        if (rider != 0) {
            return static_cast<float>(rider % 4) * 2 - 3;
        }
        return !m_jumps && time > 12 && time < 15 ? 30.0f : 2 * std::sin(time);
    }

    const WorldMap& m_map;
    std::vector<RiderInput> m_inputs;
    bool m_jumps;
};

const char* nameOf(RideEventKind kind) {
    switch (kind) {
        case RideEventKind::CRASH: return "crashes";
        case RideEventKind::PUT_BACK: return "is put back";
        case RideEventKind::RIDER_THROWN_OFF: return "is thrown off";
        case RideEventKind::HIT_WALL: return "hits a wall";
        case RideEventKind::HIT_OBJECT: return "hits an object";
        default: return nullptr;
    }
}

void writeLog(ScriptedRace& race) {
    constexpr const char* STATES[] = {"stands", "rides", "rear slides", "front slides", "slides", "burnout", "flies", "wheelie", "stoppie", "wheelie, slides", "stoppie, slides", "down", "down, front", "down, rear"};
    int crashes = 0, put_backs = 0;
    for (int step = 1; step <= LOG_SECONDS * race.world.rules.steps_per_second; step++) {
        race.step();
        for (const RideEvent& event : race.events) {
            crashes += event.kind == RideEventKind::CRASH ? 1 : 0;
            put_backs += event.kind == RideEventKind::PUT_BACK ? 1 : 0;
            if (const char* const what = nameOf(event.kind)) {
                std::printf("%5d %6.2f s  rider %u %s, %.0f\n", step, static_cast<float>(step) * race.world.rules.stepSeconds(), event.rider.index, what, event.strength);
            }
        }
        if (step % (race.world.rules.steps_per_second / 2) == 0) {
            const Rider& player = *race.world.riders.find({0, 1});
            const Bike& bike = player.machine;
            std::printf("%5d %6.2f s  %-14s %5.1f m/s, lean %4.0f, at (%.1f, %.1f, %.1f), offset %.1f, gear %d, %.0f of %.0f health, place %u\n", step,
                        static_cast<float>(step) * race.world.rules.stepSeconds(), STATES[static_cast<int>(bike.state)], bike.body.speed, bike.body.euler.x * 57.29578f, bike.body.pos.x,
                        bike.body.pos.y, bike.body.pos.z, player.path.offset, bike.gear, bike.health, bike.max_health, player.place);
        }
    }
    std::printf("%d crashes, %d put back\n", crashes, put_backs);
}

void copyInto(Picture& sheet, const Picture& picture, int left, int top) {
    for (int y = 0; y < picture.height; y++) {
        const auto from = picture.pixels.begin() + static_cast<std::ptrdiff_t>(y) * picture.width * 4;
        std::copy(from, from + static_cast<std::ptrdiff_t>(picture.width) * 4,
                  sheet.pixels.begin() + (static_cast<std::ptrdiff_t>(top + y) * sheet.width + left) * 4);
    }
}

}  // namespace

int main(int argc, char** argv) {
    const bool jumps = argc > 1 && std::string(argv[1]) == "jump";
    argc -= jumps ? 1 : 0;
    argv += jumps ? 1 : 0;
    const auto argument = [&](int i, int otherwise) { return argc > i ? std::atoi(argv[i]) : otherwise; };
    if (argc < 3 || (std::string(argv[2]) != "log" && argc < 4)) {
        std::puts("ride_pictures [jump] ROM log | ROM FOLDER NAME FIRST COUNT EVERY [RIDER]");
        return 1;
    }
    LogWatch log;
    const std::optional<Assets> assets = loadAssets(readWholeFile(argv[1]));
    if (!assets) {
        return 1;
    }
    ScriptedRace race(*assets, jumps);
    if (std::string(argv[2]) == "log") {
        writeLog(race);
        return 0;
    }
    const int first = argument(4, 60), count = argument(5, 4), every = argument(6, 15);
    const std::unique_ptr<Renderer> renderer = startRenderer(false);
    renderer->setSettings({.fill_window = true});
    const UploadedAssets uploaded = uploadAssets(*renderer, *assets);
    Scene around = worldScene(*assets, uploaded);
    Canvas canvas(*renderer, WIDTH, HEIGHT);
    RaceShow show(*assets, uploaded);
    std::vector<RaceView> views;
    views.emplace_back(RiderId{static_cast<std::uint32_t>(argument(7, 0)), 1});
    const RaceLook look;
    const Ground ground = {assets->world, race.world.content.ride_tuning.surfaces};

    Picture sheet = {WIDTH * ACROSS, HEIGHT * ((count + ACROSS - 1) / ACROSS), {}};
    sheet.pixels.resize(static_cast<std::size_t>(sheet.width) * static_cast<std::size_t>(sheet.height) * 4);
    int drawn = 0;
    for (int step = 1; drawn < count; step++) {
        race.step();
        show.step(race.world);
        views[0].step(show, static_cast<float>(step) * race.world.rules.stepSeconds(), ground, look.bugs, race.world.rules.stepSeconds());
        show.draw(1, race.world.rules.stepSeconds(), look, views);
        if (step < first || (step - first) % every != 0) {
            continue;
        }
        around.seconds = static_cast<double>(step) * race.world.rules.stepSeconds();
        copyInto(sheet, canvas.draw({views[0].toView(around)}), drawn % ACROSS * WIDTH, drawn / ACROSS * HEIGHT);
        drawn++;
    }
    savePicture(sheet, std::format("{}/{}.ppm", argv[2], argv[3]));
    return log.problems() == 0 ? 0 : 1;
}
