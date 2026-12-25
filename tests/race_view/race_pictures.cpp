// Not a test: runs a race of the original and draws it with our cameras and renderer, for us to look at.
//
//     race_pictures FOLDER list                               what happens when in each of the standard races
//     race_pictures FOLDER RACE FIRST COUNT EVERY VIEWS [bugs|fixed] [FIRST_RACER]
//
// The second makes one sheet, RACE_FIRST_VIEWS.ppm: COUNT pictures, one after each EVERY frames of the
// original (30 a second) from FIRST on. The switches of the original's bugs are as by default, all on or all off.
#include <cstdio>
#include <cstdlib>
#include <format>
#include <string>

#include "../original/calls.hpp"
#include "../render/real_assets.hpp"
#include "../render/render_test_tools.hpp"
#include "game/riders/figure.hpp"
#include "race_view/race_view.hpp"

namespace {

constexpr int WIDTH = 480, HEIGHT = 360;  // of one picture
constexpr int ACROSS = 4;

// What isn't in our World yet.
void fillRest(OriginalRace& race, World& world) {
    constexpr u32 SKIN = 0x1C;
    for (auto [id, rider] : world.riders) {
        const int skin = static_cast<int>(race.console().cpu.read32(race.memory().racerAddress(static_cast<int>(id.index)) + SKIN));
        rider.figure = originalFigure(skin);
    }
}

void listEvents(const OriginalGame& game) {
    for (const RaceSetup& setup : standardRaces()) {
        std::printf("%s:\n", setup.name.c_str());
        OriginalRace race(game, setup);
        race.start();
        RaceCopy copy = race.memory().makeCopy();
        std::array<std::string, 4> doing;
        for (int frame = 1; race.step(); frame++) {
            race.memory().read(copy);
            for (auto [id, rider] : copy.world.riders) {
                if (id.index >= doing.size()) {
                    continue;
                }
                const Bike& bike = rider.machine;
                std::string now = "rides";
                if (bike.tumbling) {
                    now = "tumbles";
                } else if (bike.airborne_timer > 0.3f) {
                    now = "flies";
                } else if (bike.wheelie_timer > 0.3f) {
                    now = "wheelie";
                } else if (bike.wheel[WheelPlace::REAR].state == WheelState::SLIDING && bike.body.speed > 10) {
                    now = "slides";
                } else if (std::abs(bike.body.euler.x) > 0.7f) {
                    now = "leans";
                }
                if (now != doing[id.index] && now != "rides") {
                    std::printf("  %5d racer %u %s\n", frame, id.index, now.c_str());
                }
                doing[id.index] = now;
            }
        }
    }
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
    const std::shared_ptr<const OriginalGame> game = originalGameForTests();
    if (argc < 3 || !game) {
        std::printf("race_pictures FOLDER list|RACE FIRST COUNT EVERY VIEWS [bugs|fixed] [FIRST_RACER]; needs the ROM and the decomp\n");
        return 1;
    }
    const std::string folder = argv[1];
    if (std::string(argv[2]) == "list") {
        listEvents(*game);
        return 0;
    }
    const auto argument = [&](int i, int otherwise) { return argc > i ? std::atoi(argv[i]) : otherwise; };
    const int number = argument(2, 0), first = argument(3, 100), count = argument(4, 8), every = argument(5, 3), players = argument(6, 1);
    const std::string bugs = argc > 7 ? argv[7] : "";
    const int first_racer = argument(8, 0);

    LogWatch log;
    const std::optional<Assets> assets = loadAssets(readWholeFile(game->rom_path));
    if (!assets) {
        return 1;
    }
    const std::unique_ptr<Renderer> renderer = startRenderer(false);
    const UploadedAssets uploaded = uploadAssets(*renderer, *assets);
    Scene around = worldScene(*assets, uploaded);
    Canvas canvas(*renderer, WIDTH, HEIGHT);

    RaceShow show(*assets, uploaded);
    std::vector<RaceView> views;
    for (const ScreenPart& part : splitScreen(players)) {
        views.emplace_back(RiderId{static_cast<std::uint32_t>(first_racer + part.number), 1}, part);
    }
    RaceLook look;
    if (bugs == "bugs" || bugs == "fixed") {
        look.bugs = OriginalBugs::fromBits(bugs == "bugs" ? ~std::uint64_t(0) : 0, BugScope::LOOK_ONLY);
    }

    OriginalRace race(*game, standardRaces()[static_cast<std::size_t>(number)]);
    race.start();
    RaceCopy copy = race.memory().makeCopy();
    const Ground ground = {assets->world, copy.world.content.ride_tuning.surfaces};
    const float frame_seconds = 1.0f / static_cast<float>(race.setup().frames_per_second);
    Picture sheet = {WIDTH * ACROSS, HEIGHT * ((count + ACROSS - 1) / ACROSS), {}};
    sheet.pixels.resize(static_cast<std::size_t>(sheet.width) * static_cast<std::size_t>(sheet.height) * 4);
    int drawn = 0;
    for (int frame = 1; drawn < count && race.step(); frame++) {
        race.memory().read(copy);
        fillRest(race, copy.world);
        show.step(copy.world);
        for (RaceView& view : views) {
            view.step(show, static_cast<float>(frame) * frame_seconds, ground, look.bugs, frame_seconds);
        }
        show.draw(1, frame_seconds, look, views);
        if (frame < first || (frame - first) % every != 0) {
            continue;
        }
        around.seconds = static_cast<double>(frame) * frame_seconds;
        std::vector<View> shown;
        for (const RaceView& view : views) {
            shown.push_back(view.toView(around));
        }
        copyInto(sheet, canvas.draw(shown), drawn % ACROSS * WIDTH, drawn / ACROSS * HEIGHT);
        drawn++;
    }
    std::printf("%zu skid marks\n", show.marks().all().size());
    savePicture(sheet, std::format("{}/race{}_{}_{}{}.ppm", folder, number, first, players, bugs.empty() ? "" : "_" + bugs));
    return log.problems() == 0 ? 0 : 1;
}
