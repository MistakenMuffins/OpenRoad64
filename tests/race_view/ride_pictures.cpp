// Not a test: a race that only our own code moves, for us to look at. Nothing of the original runs here.
//
//     ride_pictures [jump] ROM log                                      what happens when
//     ride_pictures [jump] ROM FOLDER NAME FIRST COUNT EVERY [RIDER]    a sheet of COUNT pictures, one after each EVERY steps
//
// With fight=WEAPON instead of jump, a number from 1 on (see weapon.hpp), the player rides beside the others and strikes all the
// time with that weapon; with fight=0 he kicks. With sit=MODEL he sits in a vehicle or, if the game has none of that model, in an object
// that flies along the road: sit=base:model_blimp@60 with the camera 60 m away. The number can be followed by more views: fight=5x4.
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
#include "game/cars/free_cars.hpp"
#include "game/race/race_content.hpp"
#include "game/race/race_step.hpp"
#include "game/riders/figure.hpp"
#include "game/things/motion.hpp"
#include "game/things/moving_object.hpp"
#include "game/things/seats.hpp"
#include "race_view/race_view.hpp"

namespace {

constexpr int WIDTH = 960, HEIGHT = 540;  // of one picture
constexpr int ACROSS = 2;
constexpr int RIDERS = 8;
constexpr int LOG_SECONDS = 60;

class ScriptedRace {
public:
    static constexpr int NO_FIGHT = -1;

    ScriptedRace(const Assets& assets, bool jumps, int fight, const std::string& seat) : m_map(assets.world), m_inputs(RIDERS), m_jumps(jumps), m_fight(fight), m_seat(seat.substr(0, seat.find('@'))), m_camera_distance(seat.find('@') != std::string::npos ? std::strtof(seat.c_str() + seat.find('@') + 1, nullptr) : FITS_SIZE) {
        world.content = raceContent(assets);
        world.rules.level = jumps ? RaceLevel::LEVEL_1 : RaceLevel::LEVEL_3;
        world.random.seed = 64;
        constexpr const char* BIKES[] = {"base:bike_dumoto_750", "base:bike_firecracker_700", "base:bike_rattler_950", "base:bike_dumoto_600"};
        constexpr const char* FIRST_BIKE = "base:bike_dumoto_500";
        std::vector<NewRider> riders;
        for (int i = 0; i < RIDERS; i++) {
            const bool is_cruiser = i % 4 == 2;
            riders.push_back({std::format("Rider {}", i), *TextId::parse(jumps || fight != NO_FIGHT ? FIRST_BIKE : BIKES[i % 4]), i == 0 ? RiderControl::PLAYER : RiderControl::COMPUTER,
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
        if (m_fight != NO_FIGHT) {
            fight();
        }
        if (!m_seat.empty()) {
            sit();
        }
        events.clear();
        stepRace(world, m_map, m_inputs, events);
    }

    World world;
    std::vector<RideEvent> events;

private:
    void sit() {
        constexpr float HEIGHT = 25, SPEED = 25;  // metres over the road, and a second
        Rider& player = *world.riders.find({0, 1});
        const Body& bike = player.machine.body;
        if (world.step == 8 * static_cast<std::uint32_t>(world.rules.steps_per_second)) {
            const auto kind = static_cast<int>(std::ranges::find(m_map.object_kinds, *TextId::parse(m_seat), &ObjectKind::model) - m_map.object_kinds.begin());
            const auto model = std::ranges::find(world.content.vehicles, kind, &VehicleModel::object_kind);
            const Vec3f place = RR_vec3Add(bike.pos, RR_vec3Scale(bike.axes.x, 30));
            Seat seat;
            seat.camera_distance = m_camera_distance;
            if (model != world.content.vehicles.end()) {
                seat.vehicle = addFreeCar(world, static_cast<int>(model - world.content.vehicles.begin()), place, bike.euler.z);
            } else {
                seat.object = addObject(world, kind, {place.x, place.y, place.z + HEIGHT}, bike.euler.z);
            }
            sitIn(world, player, seat);
            const Vec3f size = seatSize(world, seat);
            std::printf("%s: %.1f x %.1f x %.1f m\n", m_seat.c_str(), size.x, size.y, size.z);
        }
        if (MovingObject* const craft = world.objects.find(player.seat.object)) {
            const float heading = headingOf(*craft) - static_cast<float>(m_inputs[0].steer) / 80 * world.rules.stepSeconds();
            setRotation(world, *craft, {.heading = heading, .pitch = -0.1f});
            setVelocity(world, *craft, {std::cos(heading) * SPEED, std::sin(heading) * SPEED, 0});
        }
    }
    void fight() {
        constexpr int HOLD = 12, PAUSE = 30;  // steps
        Rider& player = *world.riders.find({0, 1});
        RiderInput& input = m_inputs[0];
        // Two of them ride side by side, held there by a push.
        Rider& partner = *world.riders.find({1, 1});
        input = roadInput(world, player, 0);
        m_inputs[1] = roadInput(world, partner, 1.2f);
        const Vec3f apart = RR_vec3Sub(player.machine.body.pos, partner.machine.body.pos);
        const float ahead = RR_vec3Dot(apart, player.machine.body.axes.x);
        if (player.body.on_bike && partner.body.on_bike && player.machine.body.speed > 5) {
            partner.machine.body.vel = RR_vec3Add(partner.machine.body.vel, RR_vec3Scale(player.machine.body.axes.x, std::clamp(ahead, -10.0f, 10.0f) * 0.1f));
            input.throttle = ahead > 3 ? 0 : input.throttle;
        }
        if (world.step % 25 == 0) {  // things to pick up ahead of them, one kind after the other
            constexpr float AHEAD = 45;
            const auto kind = static_cast<PickupKind>(world.step / 25 % PICKUP_KIND_COUNT);
            world.race.pickups.push_back({kind, RR_vec3Add(player.machine.body.pos, RR_vec3Scale(player.machine.body.axes.x, AHEAD))});
        }
        if (m_fight > 0 && !player.body.attack.attacking) {
            const auto weapon = static_cast<Weapon>(m_fight);
            player.machine.weapon_count[weapon] = isCarried(weapon) ? 3 : 0;
            player.body.attack.selected = weapon;
        }
        const RideButton button = m_fight == 0 ? RideButton::KICK : (world.step / PAUSE) % 2 == 0 ? RideButton::PUNCH : RideButton::BACKHAND;
        input.buttons.set(button, world.step % PAUSE < HOLD);
        if (world.step % 100 == 0) {
            for (auto [id, rider] : world.riders) {
                rider.machine.health = rider.machine.max_health;  // nobody drops out
            }
        }
    }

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
    int m_fight;
    std::string m_seat;
    float m_camera_distance;
};

const char* nameOf(RideEventKind kind) {
    switch (kind) {
        case RideEventKind::CRASH: return "crashes";
        case RideEventKind::ATTACK_SWING: return "strikes";
        case RideEventKind::BLOW: return "is hit";
        case RideEventKind::STUNNED: return "is stunned";
        case RideEventKind::BLINDED: return "is blinded";
        case RideEventKind::BIKE_KICKED: return "is kicked at the bike";
        case RideEventKind::PICKED_UP: return "picks something up";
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
    int fight = ScriptedRace::NO_FIGHT, players = 1;
    const std::string kind = argc > 1 ? argv[1] : "";
    const bool fights = kind.starts_with("fight=");
    if (fights) {
        fight = std::atoi(kind.c_str() + 6);
        players = kind.find('x') != std::string::npos ? std::atoi(kind.c_str() + kind.find('x') + 1) : 1;
    }
    const std::string seat = kind.starts_with("sit=") ? kind.substr(4) : "";
    const int options = jumps || fights || !seat.empty() ? 1 : 0;
    argc -= options;
    argv += options;
    const auto argument = [&](int i, int otherwise) { return argc > i ? std::atoi(argv[i]) : otherwise; };
    if (argc < 3 || (std::string(argv[2]) != "log" && argc < 4)) {
        std::puts("ride_pictures [jump|fight=WEAPON|sit=MODEL] ROM log | ROM FOLDER NAME FIRST COUNT EVERY [RIDER]");
        return 1;
    }
    LogWatch log;
    const std::optional<Assets> assets = loadAssets(readWholeFile(argv[1]));
    if (!assets) {
        return 1;
    }
    ScriptedRace race(*assets, jumps, fight, seat);
    if (std::string(argv[2]) == "log") {
        writeLog(race);
        return 0;
    }
    const int first = argument(4, 60), count = argument(5, 4), every = argument(6, 15);
    const std::unique_ptr<Renderer> renderer = startRenderer(false);
    renderer->setSettings({.aspect_ratio = FILLS_WINDOW});
    const UploadedAssets uploaded = uploadAssets(*renderer, *assets);
    Scene around = worldScene(*assets, uploaded);
    Canvas canvas(*renderer, WIDTH, HEIGHT);
    RaceShow show(*assets, uploaded);
    std::vector<RaceView> views;
    for (const ScreenPart& part : splitScreen(players)) {
        views.emplace_back(RiderId{static_cast<std::uint32_t>(argument(7, 0) + part.number), 1}, part);
    }
    const RaceLook look;
    const Ground ground = {assets->world, race.world.content.ride_tuning.surfaces};

    Picture sheet = {WIDTH * ACROSS, HEIGHT * ((count + ACROSS - 1) / ACROSS), {}};
    sheet.pixels.resize(static_cast<std::size_t>(sheet.width) * static_cast<std::size_t>(sheet.height) * 4);
    int drawn = 0;
    for (int step = 1; drawn < count; step++) {
        race.step();
        show.step(race.world);
        for (RaceView& view : views) {
            view.step(show, static_cast<float>(step) * race.world.rules.stepSeconds(), ground, look.bugs, race.world.rules.stepSeconds());
        }
        show.tell(race.events, views, look.bugs);
        show.draw(1, race.world.rules.stepSeconds(), look, views);
        if (step < first || (step - first) % every != 0) {
            continue;
        }
        around.seconds = static_cast<double>(step) * race.world.rules.stepSeconds();
        std::vector<View> seen;
        for (const RaceView& view : views) {
            seen.push_back(view.toView(around));
        }
        copyInto(sheet, canvas.draw(seen), drawn % ACROSS * WIDTH, drawn / ACROSS * HEIGHT);
        drawn++;
    }
    savePicture(sheet, std::format("{}/{}.ppm", argv[2], argv[3]));
    return log.problems() == 0 ? 0 : 1;
}
