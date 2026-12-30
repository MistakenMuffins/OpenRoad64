// The main game's menus without a visible window: goes through all pages by mouse and keys, checks what they choose, and saves
// pictures of them in both styles and several window shapes. Needs no network, so it can run beside other tests.
//
//   menu_test <your ROM> <empty folder for pictures and test files> <art folder> [mods]
//
// With "mods" only the pages of who joins and lacks a mod.

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <algorithm>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <functional>
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "assets/assets.hpp"
#include "core/lang.hpp"
#include "debug/log.hpp"
#include "game/race/race_content.hpp"
#include "game/race/bezier2.hpp"
#include "game/race/rules.hpp"
#include "game/race/track_path.hpp"
#include "game/world.hpp"
#include "worlds/world_file.hpp"
#include "launcher/launcher.hpp"
#include "program/crash_message.hpp"
#include "program/languages.hpp"

namespace {

int s_failures = 0;
std::vector<std::string> s_warnings;  // from the log

void check(bool passed, const std::string& what) {
    std::printf("%s  %s\n", passed ? "ok  " : "FAIL", what.c_str());
    s_failures += passed ? 0 : 1;
}

class MenuTest {
public:
    MenuTest(SDL_Window* window, SDL_Renderer* renderer, const std::string& settings, std::string folder, const std::string& art)
        : m_window(window), m_renderer(renderer), m_folder(std::move(folder)), m_launcher(window, renderer, settings, art), m_page(m_launcher.racePage()) {}

    void run() {
        mouse(Launcher::rowRect(0), 0.25f, SDL_BUTTON_LEFT);
        testIntro();
        check(m_page.isOpen() && isAt("base:main"), "Start opens the main menu");
        testMain();
        testRacePage();
        testCredits();
        testEnd();
        testOut();
        testBigGame();
        testOptions();
        testReplays();
        testMultiplayer();
        testThrash();
        testBikes();
        testAllTracks();
        testOnline();
        testBack();
        testMissingMods();
        check(s_warnings.empty(), "nothing went wrong on the way" + (s_warnings.empty() ? "" : ": " + s_warnings.front()));
    }

    void runMods() {
        mouse(Launcher::rowRect(0), 0.25f, SDL_BUTTON_LEFT);
        testMissingMods();
        for (const std::string& warning : s_warnings) {
            std::printf("      %s\n", warning.c_str());
        }
    }

    // With races that somebody has made: see writeRaces().
    void runRaces() {
        mouse(Launcher::rowRect(0), 0.25f, SDL_BUTTON_LEFT);
        testIntro();
        click("multiplayer");
        click("go_on");
        const RaceChoices& choices = m_launcher.raceChoices();
        const auto track = [&] { return choices.track.text(); };
        const auto toRace = [&](const std::string& id) {
            for (int i = 0; i < 20 && track() != id; i++) {
                clickValue("race");
            }
            return track() == id;
        };
        const ComputerRiders riders_before = choices.computer_riders;
        clickValue("race", 0.02f);
        check(track() == "my_races:race_1" && row("race").value == "7" && row("level").value == "1", "the custom race is behind the six of level 1, not " + row("race").value + ": " + track());
        check(choices.computer_riders == ComputerRiders{4, riders_before.skill, 2} && choices.police && choices.police->most_riders == 2 && choices.weather && choices.weather->rain > 0 && choices.sun_height == -24.0f, "with its own riders, police, weather and time");
        settle();
        picture("custom_race");
        clickValue("race");
        check(track().starts_with("base:") && choices.computer_riders == riders_before && !choices.police && !choices.weather && !choices.sun_height && row("race").value == "1", "the next race is as it was before");
        for (int i = 0; i < 10 && row("level").value != langText("race.level.custom"); i++) {
            clickValue("level");
        }
        check(row("level").value == langText("race.level.custom") && track() == "my_races:race_2", "the other one has a list of its own");
        check(raceLevel(choices) == RaceLevel::LEVEL_4 && shopLevel(choices.players[0].bike) == RaceLevel::LEVEL_4, "with bikes of level 4");
        settle();
        picture("custom_level");
        clickValue("level");
        check(row("level").value != langText("race.level.custom") && track().starts_with("base:"), "and one can leave it");
        while (row("level").value != "1") {
            clickValue("level");
        }
        key(SDLK_ESCAPE);
        check(isAt("base:multiplayer"), "the kind of race is a page before");
        while (!isCircuit(choices.mode)) {
            clickValue("type");
        }
        click("go_on");
        check(toRace("my_races:race_3"), "a circuit is among the arenas");

        click("bikes");
        check(isAt("base:bikes") && choices.players[0].weapon == Weapon::NONE, "the weapon is as usual at first");
        settle(600);
        picture("weapon_usual");
        std::set<Weapon> weapons;
        for (int i = 0; i < 40; i++) {
            weapons.insert(choices.players[0].weapon);
            clickValue("weapon");
        }
        std::printf("      %zu weapons\n", weapons.size());
        check(static_cast<int>(weapons.size()) == WEAPON_COUNT, "all weapons can be chosen, and fists");
        const Weapon before = choices.players[0].weapon;
        press(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER);
        check(choices.players[0].weapon != before, "a gamepad's shoulder button takes the next one");
        press(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER);
        check(choices.players[0].weapon == before, "and the other one goes back");
        for (int i = 0; i < 40 && choices.players[0].weapon != Weapon::NUNCHAKU; i++) {
            clickValue("weapon");
        }
        settle(300);
        picture("weapon");
        key(SDLK_ESCAPE);
        key(SDLK_ESCAPE);
        m_launcher.ui().scripts().open("base:main");

        std::filesystem::remove_all(std::filesystem::path(m_folder) / "saves");
        click("big_game");
        click("new");
        type("Zoe");
        for (int i = 0; i < 3; i++) {
            key(SDLK_RETURN);
        }
        check(isAt("base:big_game_races"), "the Big Game's races");
        for (int i = 0; i < 5; i++) {
            clickValue("race", 0.98f);
        }
        check(row("race").value == "6", "the last usual one");
        clickValue("race", 0.98f);
        check(row("race").value == "7", "and behind it the custom one");
        settle();
        picture("custom_big_game");
        ride([&](Rider& rider) {
            check(track() == "my_races:race_1" && choices.computer_riders.count == 4 && choices.computer_riders.aggression == 2 && choices.weather && choices.weather->rain > 0, "which is ridden as it was made");
            rider.info.finished = true;
            rider.place = 1;
        });
        check(isAt("base:big_game_result"), "and has a result");
        check(s_warnings.empty(), "nothing went wrong on the way" + (s_warnings.empty() ? "" : ": " + s_warnings.front()));
    }

    // With one mod or more that bring maps, beside the program.
    void runMaps() {
        mouse(Launcher::rowRect(0), 0.25f, SDL_BUTTON_LEFT);
        testIntro();
        click("multiplayer");
        click("go_on");
        const auto track = [&] { return m_launcher.raceChoices().track.text(); };
        check(isAt("base:thrash") && row("map").value == langText("thrash.map.original") && track().starts_with("base:"), "a mod's map adds a row, and the original's is chosen");
        const SDL_FRect last = m_page.rowRect(rowOf("quit"));
        check(last.y + last.h <= 173 * 1080.0f / 240 + 1, "all rows fit without scrolling");
        settle();
        picture("map_original");
        clickValue("map");
        std::printf("      %s, mode %d\n", track().c_str(), static_cast<int>(m_launcher.raceChoices().mode));
        check(track().find(":map_") != std::string::npos && row("map").value != langText("thrash.map.original"), "a click chooses the mod's map");
        settle();
        picture("map_of_mod");
        int maps = 0;
        for (; track().find(":map_") != std::string::npos && maps < 50; maps++) {
            clickValue("map");
        }
        std::printf("      %d maps\n", maps);
        check(track().starts_with("base:") && row("map").value == langText("thrash.map.original"), "and after the last one there is the original's again");
        check(s_warnings.empty(), "nothing went wrong on the way");
    }

    // Somebody else's game with a mod that isn't here: the question, or what one has to have.
    void testMissingMods() {
        m_launcher.settings().host_for_network = false;
        const std::filesystem::path folder = std::filesystem::path(m_folder) / "host_with_mods";
        for (const auto& [id, name] : {std::pair{"base", "Open Road 64"}, {"loud_horns", "Loud Horns"}, {"taxis", "Taxis for everybody who is in a hurry"}}) {
            std::filesystem::create_directories(folder / "mods" / id);
            std::ofstream(folder / "mods" / id / "mod.json") << std::format(R"({{ "id": "{0}", "version": 3, "name": "{1}" }})", id, name);
        }
        // This PC keeps what it gets: another content each time, so that the test finds it missing again.
        std::ofstream(folder / "mods/loud_horns/main.lua") << "-- " << std::time(nullptr) << "\n";
        std::ofstream(folder / "mods/taxis/main.lua") << "-- " << std::time(nullptr) << "\n";
        const std::filesystem::path shipped = std::filesystem::path(SDL_GetBasePath()) / "mods/base";
        std::filesystem::copy(shipped, folder / "mods/base", std::filesystem::copy_options::recursive | std::filesystem::copy_options::overwrite_existing);
        std::ifstream rom(m_launcher.settings().rom_path, std::ios::binary);
        const std::optional<Assets> assets = loadAssets(std::vector<std::uint8_t>(std::istreambuf_iterator<char>(rom), {}));
        for (const bool is_allowed : {false, true}) {
            std::unique_ptr<OnlineGame> host;
            std::string problem;
            int port = 18820;
            for (; !host && port < 18830; port++) {
                problem.clear();
                host = OnlineGame::host({assets->world, assets->tracks, raceContent(*assets), folder}, RaceChoices(), m_launcher.settings().bugs, {port, false, is_allowed}, problem);
            }
            check(host != nullptr, "somebody hosts with two mods " + problem);
            if (!host) {
                return;
            }
            m_launcher.settings().join_address = "127.0.0.1:" + std::to_string(port - 1);
            m_launcher.ui().scripts().open("base:multiplayer");
            m_launcher.ui().scripts().open("base:join");
            settle(100);
            click("join");
            const auto waitWithHost = [&](const auto& is_done) {
                return wait([&] {
                    host->update(SDL_GetTicksNS());
                    return is_done();
                });
            };
            check(wait([&] { return m_page.online() != nullptr; }), "one can try to join");
            if (is_allowed) {
                check(waitWithHost([&] { return rowOf("get_mods") >= 0; }) && row("mod_1_1").label == "Loud Horns, version 3" && row("mod_2_1").label.starts_with("Taxis for") && rowOf("mod_2_2") > 0, "the question names the mods");
                settle(600);
                picture("mods_question");
                click("get_mods");
                check(waitWithHost([&] { return m_page.online() != nullptr && m_page.online()->isConnected(); }), "after a yes one is in the game");
                m_launcher.ui().scripts().closeMenus();
            } else {
                check(waitWithHost([&] { return m_page.online() == nullptr; }), "without downloads one stays out");
                settle(600);
                picture("mods_missing");
                m_launcher.ui().scripts().open("base:main");
            }
        }
    }

private:
    void key(SDL_Keycode code) {
        SDL_Event event = {};
        event.type = SDL_EVENT_KEY_DOWN;
        event.key.key = code;
        event.key.scancode = SDL_GetScancodeFromKey(code, nullptr);
        m_launcher.handleEvent(event);
    }
    // `across`: 0 is the left end, 1 the right one. Button 0 only moves there.
    void mouse(const SDL_FRect& rect, float across, Uint8 button) {
        int height = 0;
        SDL_GetWindowSize(m_window, nullptr, &height);
        const float x = (rect.x + rect.w * across) * static_cast<float>(height) / 1080;
        const float y = (rect.y + rect.h / 2) * static_cast<float>(height) / 1080;
        SDL_Event event = {};
        event.type = button == 0 ? SDL_EVENT_MOUSE_MOTION : SDL_EVENT_MOUSE_BUTTON_DOWN;
        if (button == 0) {
            event.motion.x = x;
            event.motion.y = y;
        } else {
            event.button.button = button;
            event.button.x = x;
            event.button.y = y;
        }
        m_launcher.handleEvent(event);
    }
    int rowOf(const std::string& name) {
        const std::vector<MenuRow> rows = m_page.rows();
        const auto found = std::ranges::find(rows, name, &MenuRow::key);
        return found == rows.end() ? -1 : static_cast<int>(found - rows.begin());
    }
    MenuRow row(const std::string& name) {
        const int number = rowOf(name);
        check(number >= 0, "there is a row '" + name + "'");
        return number >= 0 ? m_page.rows()[static_cast<std::size_t>(number)] : MenuRow{};
    }
    bool hasRow(const std::string& name) { return rowOf(name) >= 0; }
    // With the wheel, over the list, until the row can be seen.
    void scrollTo(const std::string& name) {
        constexpr float TOP = 200, BOTTOM = 700;  // of any page's list, in layout units
        for (int i = 0; i < 40; i++) {
            const SDL_FRect rect = m_page.rowRect(rowOf(name));
            if (rect.y >= TOP && rect.y + rect.h <= BOTTOM) {
                return;
            }
            SDL_Event event = {};
            event.type = SDL_EVENT_MOUSE_WHEEL;
            event.wheel.y = rect.y < TOP ? 1.0f : -1.0f;
            const float before = rect.y;
            m_launcher.handleEvent(event);
            if (m_page.rowRect(rowOf(name)).y == before) {
                return;  // the end of the list
            }
        }
    }
    void click(const std::string& name) { mouse(m_page.rowRect(rowOf(name)), 0.2f, SDL_BUTTON_LEFT); }
    void clickValue(const std::string& name, float across = 0.5f) { mouse(m_page.valueRect(rowOf(name)), across, SDL_BUTTON_LEFT); }
    bool isAt(const std::string& id) { return m_page.openId() == id; }

    void picture(const std::string& name) {
        struct Shape {
            int width, height;
            const char* name;
        };
        for (const Shape shape : {Shape{960, 720, "4x3"}, {1280, 720, "16x9"}, {1680, 720, "21x9"}}) {
            for (const int style : {0, 1}) {
                m_launcher.settings().graphics_style = style;
                SDL_SetWindowSize(m_window, shape.width, shape.height);
                SDL_SyncWindow(m_window);
                SDL_PumpEvents();
                m_launcher.draw(1.3f);
                SDL_Surface* const drawn = SDL_RenderReadPixels(m_renderer, nullptr);
                const std::string path = m_folder + "/" + name + "_" + shape.name + (style == 0 ? "_original.png" : "_new.png");
                if (drawn == nullptr || !SDL_SavePNG(drawn, path.c_str())) {
                    check(false, path);
                }
                SDL_DestroySurface(drawn);
            }
        }
        m_launcher.settings().graphics_style = 0;
        SDL_SetWindowSize(m_window, 1280, 720);
        SDL_SyncWindow(m_window);
    }
    // Rows that have just opened slide in from the left.
    void settle(Uint64 milliseconds = 1400) {
        const Uint64 end = SDL_GetTicks() + milliseconds;
        while (SDL_GetTicks() < end) {
            m_launcher.draw(1);
        }
    }

    // Pretends that this time passes, from so many seconds from now on, with pictures all the while.
    void pass(double from, double to, bool is_seen = true) {
        const Uint64 now = SDL_GetTicksNS();
        for (double seconds = from; seconds <= to; seconds += 0.2) {
            m_page.update(now + static_cast<Uint64>(seconds * 1e9), is_seen);
        }
    }

    // The logos, the title, and the demo that comes by itself.
    void testIntro() {
        check(isAt("base:intro"), "the program begins with the logos");
        key(SDLK_RETURN);
        check(isAt("base:title"), "Enter skips them");
        settle();
        picture("title");
        pass(0, 11, false);
        check(!m_page.takeStart(), "the title waits while the settings are open");
        m_page.update(SDL_GetTicksNS() + 40 * SDL_NS_PER_SECOND);
        check(!m_page.takeStart(), "it also waits while the program is busy");
        pass(40, 52);
        const RaceChoices& choices = m_launcher.raceChoices();
        check(m_page.takeStart() && choices.demo == 0 && choices.computer_riders.count == 11, "and then the demo comes");
        m_page.update(SDL_GetTicksNS() + 52 * SDL_NS_PER_SECOND);
        check(m_launcher.ui().scripts().takeMessage().empty(), "the loading picture doesn't ask for it again");
        m_page.raceLeft(nullptr, true);
        check(isAt("base:title") && !choices.demo && !m_page.takeStart(), "after it there is the title again");
        pass(0, 12);
        check(m_page.takeStart() && choices.demo == 1, "which brings the next demo");
        m_page.raceLeft(nullptr, true);
        key(SDLK_ESCAPE);
    }

    // The pages after a race that was over, one after the other.
    void leaveEndedRace(const std::string& name, World& world, const std::vector<RiderId>& own, const std::vector<RideEvent>& events) {
        UiScripts& scripts = m_launcher.ui().scripts();
        scripts.setRace(&world, own);
        scripts.raceStarted();
        scripts.sendRideEvents(events);
        scripts.raceEnded();
        scripts.setRace(nullptr, {});
        m_page.raceLeft(world.riders.find(own.front()), true);
        check(isAt("base:statistics"), "after a race that is over comes the rap sheet");
        m_heard.clear();
        SDL_Delay(2000);  // as if something were loading
        settle(100);
        check(m_heard.empty(), "it only begins once it is seen");
        settle(4000);  // its lines come one by one
        picture(name + "_rap_sheet");
        key(SDLK_RETURN);
    }

    void testEnd() {
        for (const int count : {4, 32}) {
            World world;
            world.race.phase = RacePhase::OVER;
            std::vector<RiderId> ids;
            for (int i = 0; i < count; i++) {
                const RiderId id = world.riders.add({});
                Rider& rider = *world.riders.find(id);
                rider.name = i == 2 ? "Somebody with a rather long name" : std::format("Rider {}", i + 1);
                rider.control = i == 1 ? RiderControl::PLAYER : RiderControl::COMPUTER;
                rider.info.finished = i < count - 1;
                rider.info.race_time = 60000 + 1234 * static_cast<std::uint32_t>(i);
                ids.push_back(id);
            }
            const std::vector<RideEvent> events = {{.kind = RideEventKind::BLOW, .rider = ids[0], .other = ids[1]}, {.kind = RideEventKind::BLOW, .rider = ids[0], .other = ids[1]},
                                                   {.kind = RideEventKind::STUNNED, .rider = ids[1], .other = ids[0]}, {.kind = RideEventKind::STUNNED, .rider = ids[1], .other = ids[0]}};
            m_launcher.ui().scripts().setSound([&](const std::string& name) {
                m_heard.push_back(name);
                return true;
            }, {}, {});
            leaveEndedRace(std::format("race_{}", count), world, {ids[1]}, events);
            check(m_heard == std::vector<std::string>{"batteries", "lightning_rod"}, "each line of it has its sound, once");
            m_launcher.ui().scripts().setSound({}, {}, {});
            check(isAt("base:race_finished"), "and at last what place he has");
            settle();
            picture(std::format("race_{}_finished", count));
            key(SDLK_RETURN);
            check(isAt("base:main"), "then he is where he was");

            for (std::size_t i = 0; i < ids.size(); i++) {
                Rider& rider = *world.riders.find(ids[i]);
                rider.gang = i == 1 ? Gang::COPS : Gang::NONE;
                rider.info.finished = false;
                rider.info.busted = i > 2;
                rider.score = i == 1 ? count - 3 : 0;
            }
            world.rules.mode = GameMode::COP;
            RaceChoices& choices = m_launcher.raceChoices();
            const GameMode before = std::exchange(choices.mode, GameMode::COP);
            leaveEndedRace(std::format("cop_{}", count), world, {ids[1]}, {});
            check(isAt("base:main"), "the rap sheet is all in cop mode");
            choices.mode = before;
        }
    }

    // A race of its own that ends badly.
    void testOut() {
        Rider rider;
        for (const bool is_busted : {false, true}) {
            rider.info.busted = is_busted;
            rider.info.wrecked = !is_busted;
            m_heard.clear();
            m_launcher.ui().scripts().setSound([&](const std::string& name) {
                m_heard.push_back(name);
                return true;
            }, {}, {});
            m_launcher.ui().scripts().raceStarted();
            m_page.raceLeft(&rider, true);
            check(isAt(is_busted ? "base:busted" : "base:wrecked"), "whoever is out has a page");
            settle();
            check(m_heard == std::vector<std::string>{is_busted ? "busted_by_man" : "wrecked"}, "which says so, once");
            m_launcher.ui().scripts().setSound({}, {}, {});
            picture(is_busted ? "busted" : "wrecked");
            key(SDLK_RETURN);
            check(isAt("base:main"), "and then goes on");
        }
        rider.info = {};
        m_page.raceLeft(&rider);
        check(isAt("base:main"), "nobody else has");
    }

    // Cop mode has the longest texts at the top of the page with everything.
    void testRacePage() {
        m_launcher.ui().scripts().open("base:race");
        for (int i = 0; i < 5 && row("mode").value != langText("race.mode.cop"); i++) {
            clickValue("mode");
        }
        check(row("mode").value == langText("race.mode.cop"), "the page with everything has Cop mode");
        for (const char* const key : {"mode", "level"}) {
            settle();
            mouse(m_page.rowRect(rowOf(key)), 0.2f, 0);
            picture(std::string("race_") + key);
        }
        while (row("mode").value != langText("race.mode.thrash")) {
            clickValue("mode");
        }
        for (int i = 0; i < 9 && m_launcher.raceChoices().level != RaceLevel::LEVEL_5; i++) {
            clickValue("level");
        }
        check(m_launcher.raceChoices().level == RaceLevel::LEVEL_5 && shopLevel(m_launcher.raceChoices().players[0].bike) == RaceLevel::LEVEL_5, "with the level comes a bike of its shop");
        for (int i = 0; i < 9 && m_launcher.raceChoices().level != RaceLevel::LEVEL_1; i++) {
            clickValue("level");
        }
        scrollTo("day_length");
        clickValue("day_length");
        check(row("day_length").value != langText("race.day_length.still"), "the time can pass");
        scrollTo("time");
        check(row("time").value == langText("race.random") && !m_launcher.raceChoices().sun_height, "at first the time is left to chance");
        clickValue("time");
        check(row("time").value == langText("race.time.day") && m_launcher.raceChoices().sun_height == 45.0f, "one can choose the day");
        clickValue("time", 0.02f);
        check(row("time").value == langText("race.random") && !m_launcher.raceChoices().sun_height, "and leave it to chance again");
        scrollTo("weather");
        check(row("weather").value == langText("race.random") && !m_launcher.raceChoices().weather, "so is the weather");
        clickValue("weather");
        check(row("weather").value == langText("race.weather.clear") && m_launcher.raceChoices().weather == Weather{}, "one can choose that it is clear");
        for (int i = 0; i < 9 && row("weather").value != langText("race.weather.storm"); i++) {
            clickValue("weather");
        }
        check(row("weather").value == langText("race.weather.storm"), "there are thunderstorms");
        settle();
        picture("race_weather");
        m_launcher.ui().scripts().open("base:weather");
        settle();
        check(isAt("base:weather") && row("rain").value == "100 %" && row("snow").value == langText("race.amount.none"), "each part of the weather is there");
        clickValue("snow");
        check(row("snow").value == "25 %", "and can be changed");
        picture("weather");
        key(SDLK_ESCAPE);
        check(row("weather").value == langText("race.weather.own"), "that is a weather of one's own");
        scrollTo("weather");
        clickValue("weather");
        check(row("weather").value == langText("race.random") && !m_launcher.raceChoices().weather, "after which it is left to chance again");
        scrollTo("day_length");
        while (row("day_length").value != langText("race.day_length.still")) {
            clickValue("day_length");
        }
        key(SDLK_ESCAPE);
    }

    void testCredits() {
        m_launcher.ui().scripts().open("base:credits");
        settle();
        for (int i = 0; i < 9; i++) {
            key(SDLK_DOWN);
        }
        picture("credits");
        key(SDLK_ESCAPE);
        m_launcher.ui().scripts().open("base:big_game_won");
        settle();
        picture("big_game_won");
        key(SDLK_ESCAPE);
        check(isAt("base:credits"), "whoever has won the Big Game sees the credits");
        key(SDLK_ESCAPE);
        check(isAt("base:main"), "and then goes back");
    }

    void testMain() {
        settle();
        mouse(m_page.rowRect(rowOf("multiplayer")), 0.2f, 0);
        check(m_page.selectedRow() == rowOf("multiplayer"), "the row under the mouse is selected");
        picture("main");
    }

    // One race of the Big Game that ends that way, with the player's rider as he is then.
    void ride(const std::function<void(Rider& rider)>& end, bool has_given_up = false) {
        click("start");
        check(m_launcher.result() == LauncherResult::START_GAME && m_launcher.raceChoices().big_game.has_value(), "Go starts a race of the Big Game");
        m_launcher.reopen();
        Rider rider;
        rider.machine.weapon_count = m_launcher.raceChoices().big_game->weapons;
        rider.body.attack.selected = m_launcher.raceChoices().big_game->in_hand;
        rider.info.racing = false;
        end(rider);
        m_page.raceLeft(&rider, false, has_given_up);
        check(!m_launcher.raceChoices().big_game, "afterwards the choices are those from before");
    }
    void type(const char* text) {
        SDL_Event event = {};
        event.type = SDL_EVENT_TEXT_INPUT;
        event.text.text = text;
        m_launcher.handleEvent(event);
    }
    void press(SDL_GamepadButton button) {
        SDL_Event event = {};
        event.type = SDL_EVENT_GAMEPAD_BUTTON_DOWN;
        event.gbutton.button = static_cast<Uint8>(button);
        m_launcher.handleEvent(event);
    }
    // With a gamepad, the keyboard and the mouse. The name itself isn't a row, so it is looked for on the saved game.
    void testName() {
        check(m_page.selectedRow() == rowOf("letter_A"), "a gamepad begins at the A");
        press(SDL_GAMEPAD_BUTTON_DPAD_RIGHT);
        press(SDL_GAMEPAD_BUTTON_SOUTH);
        check(m_page.selectedRow() == rowOf("letter_B"), "right of it is the B");
        press(SDL_GAMEPAD_BUTTON_DPAD_DOWN);
        check(m_page.selectedRow() == rowOf("letter_J"), "and below that the J");
        press(SDL_GAMEPAD_BUTTON_DPAD_LEFT);
        press(SDL_GAMEPAD_BUTTON_DPAD_LEFT);
        check(m_page.selectedRow() == rowOf("letter_P"), "left of the first letter is the line's last one");
        press(SDL_GAMEPAD_BUTTON_EAST);
        check(isAt("base:big_game_name"), "B takes a letter away");
        click("letter_Z");
        settle();
        picture("big_game_name");
        type("oe");
        check(m_page.selectedRow() == rowOf("done"), "whoever types is done with Enter");
        key(SDLK_BACKSPACE);
        type("e");
    }

    void testBigGame() {
        std::filesystem::remove_all(std::filesystem::path(m_folder) / "saves");
        click("big_game");
        check(isAt("base:big_game") && row("save_1").kind == RowKind::UNUSABLE && rowOf("save_6") >= 0, "the Big Game has six save places, all empty");
        settle();
        picture("big_game");
        click("new");
        check(isAt("base:big_game_name"), "a new game asks for a name");
        testName();
        key(SDLK_RETURN);
        check(isAt("base:big_game_shop"), "then there is the bike shop");
        settle();
        picture("big_game_shop_first");
        clickValue("bike", 0.98f);
        clickValue("bike", 0.98f);
        key(SDLK_UP);
        check(m_page.selectedRow() == rowOf("bike"), "Up and Down are for the rider");
        settle();
        picture("big_game_shop");
        key(SDLK_RETURN);
        check(isAt("base:big_game_talk"), "the gang doesn't want him yet");
        settle();
        picture("big_game_refused");
        key(SDLK_RETURN);
        check(isAt("base:big_game_races") && row("race").value == "1", "then come the races");
        clickValue("race", 0.98f);
        check(row("race").value == "2", "the next race");
        for (int i = 0; i < 5; i++) {
            clickValue("race", 0.98f);
        }
        check(row("race").value == "1", "level 1 has six");

        const std::string track_before = m_launcher.raceChoices().track.text();
        ride([](Rider& rider) {
            rider.info.finished = true;
            rider.place = 1;
            rider.rivals_downed = 3;
        });
        check(m_launcher.raceChoices().track.text() == track_before && isAt("base:big_game_result"), "the first place has a page");
        settle();
        picture("big_game_qualified");
        key(SDLK_RETURN);
        check(isAt("base:big_game_races") && row("race").value == "2", "and the next race is chosen");
        settle();
        picture("big_game_races");

        // A mouse that lies on another row is pushed a little, as by a gamepad put down beside it.
        const auto nudge = [&](const char* on, float by, Uint64 seconds) {
            int height = 0;
            SDL_GetWindowSize(m_window, nullptr, &height);
            const SDL_FRect rect = m_page.rowRect(rowOf(on));
            SDL_Event event = {};
            event.type = SDL_EVENT_MOUSE_MOTION;
            event.motion.timestamp = seconds * SDL_NS_PER_SECOND;
            event.motion.x = (rect.x + rect.w / 2) * static_cast<float>(height) / 1080;
            event.motion.y = (rect.y + rect.h / 2) * static_cast<float>(height) / 1080;
            event.motion.xrel = by;
            m_launcher.handleEvent(event);
        };
        for (int i = 0; i < 20 && m_page.selectedRow() != rowOf("save"); i++) {
            press(SDL_GAMEPAD_BUTTON_DPAD_DOWN);
        }
        check(m_page.selectedRow() == rowOf("save"), "the gamepad gets to Save game");
        nudge("shop", 1, 1);
        nudge("shop", -2, 2);
        check(m_page.selectedRow() == rowOf("save"), "a mouse that trembles beside it leaves the highlight there");
        nudge("shop", 40, 3);
        check(m_page.selectedRow() == rowOf("shop"), "one that a hand moves takes it");
        click("save");
        check(isAt("base:big_game_save"), "a page to save on");
        click("save_2");
        check(isAt("base:big_game_talk"), "it says that the game is saved");
        key(SDLK_RETURN);
        click("save");
        check(row("save_2").label.starts_with("Zoe,"), "with the name that was put in");
        settle();
        picture("big_game_save");
        click("save_2");
        check(rowOf("yes") >= 0, "it asks before it overwrites one");
        click("no");
        check(isAt("base:big_game_save"), "No goes back");
        key(SDLK_ESCAPE);

        ride([](Rider& rider) {
            rider.info.finished = true;
            rider.place = 9;
            rider.rivals_downed = 1;
        });
        settle(4500);
        picture("big_game_loser");
        key(SDLK_RETURN);
        ride([](Rider& rider) { rider.info.busted = true; });
        check(isAt("base:big_game_result"), "a fine has a page");
        settle();
        picture("big_game_busted");
        key(SDLK_RETURN);
        ride([](Rider& rider) { rider.info.wrecked = true; });
        settle();
        picture("big_game_wrecked");
        key(SDLK_RETURN);
        check(isAt("base:big_game_races"), "and so has a repair");
        ride([](Rider&) {});
        check(isAt("base:big_game_races"), "leaving a race before its start costs nothing");
        ride([](Rider&) {}, true);
        check(isAt("base:big_game_result"), "but after it a repair");
        settle();
        picture("big_game_quit_race");
        key(SDLK_RETURN);
        for (int i = 0; i < 6 && isAt("base:big_game_races"); i++) {
            ride([](Rider& rider) { rider.info.wrecked = true; });
            key(SDLK_RETURN);
        }
        check(isAt("base:big_game_talk"), "without money the game is over");
        settle();
        picture("big_game_over");
        key(SDLK_RETURN);
        check(isAt("base:big_game") && row("save_2").kind != RowKind::UNUSABLE, "back to the first page, with the saved game");

        click("save_2");
        check(isAt("base:big_game_races") && row("race").value == "2", "it goes on where it was saved");
        for (int i = 0; i < 6; i++) {
            ride([](Rider& rider) {
                rider.info.finished = true;
                rider.place = 1;
                rider.rivals_downed = 200;
            });
            if (i == 5) {
                settle();
                picture("big_game_all_qualified");
            }
            key(SDLK_RETURN);
        }
        check(isAt("base:big_game_races") && m_page.selectedRow() == rowOf("shop"), "after all races it wants a new bike");
        click("shop");
        settle();
        picture("big_game_shop_level_2");
        key(SDLK_RETURN);
        check(isAt("base:big_game_talk") && rowOf("solo") >= 0, "with it the gang asks him");
        settle();
        picture("big_game_offer");
        click("join");
        check(isAt("base:big_game_talk") && rowOf("solo") < 0, "and level 2 welcomes him");
        settle();
        picture("big_game_welcome");
        key(SDLK_RETURN);
        settle();
        picture("big_game_races_gang");
        for (int i = 0; i < 8; i++) {
            clickValue("race", 0.98f);
        }
        check(isAt("base:big_game_races") && row("race").value == "1", "it has eight races");

        key(SDLK_ESCAPE);
        check(isAt("base:big_game_quit"), "going back asks first");
        settle();
        picture("big_game_quit");
        click("no");
        check(isAt("base:big_game_races"), "No stays");
        click("quit");
        click("yes");
        check(isAt("base:big_game"), "Yes leaves the game");
        key(SDLK_ESCAPE);
        check(isAt("base:main"), "and Escape goes to the main menu");
    }

    // The row of the only saved one, or nothing.
    std::string savedReplay() {
        for (const MenuRow& row : m_page.rows()) {
            if (row.key.starts_with("saved_")) {
                return row.key;
            }
        }
        return "";
    }

    // The last race is watched, saved and deleted again. The replay itself is not a possible race: nobody rides it here.
    void testReplays() {
        std::filesystem::remove_all(std::filesystem::path(m_folder) / "replays");
        click("replays");
        check(isAt("base:replays"), "a click opens the replays");
        settle();
        picture("replays_none");
        Replay replay;
        replay.track = *TextId::parse("base:track_milk_run");
        replay.steps_per_second = 25;
        replay.steps.resize(25 * 125);
        replay.steps.front().is_whole = true;
        replay.crashes = {{100, {}, 500}};
        m_page.keepReplay(std::make_shared<const Replay>(replay));
        settle();
        check(row("watch").value == "2:05", "the last race is there with its length");
        click("watch");
        check(m_page.wantsReplay() && !m_page.takeReplay().is_only_crashes && !m_page.wantsReplay(), "it can be watched");
        click("crashes");
        check(m_page.takeReplay().is_only_crashes, "or only its crashes");
        click("save");
        check(row("save").kind == RowKind::UNUSABLE, "it is saved, and that only once");
        picture("replays");
        click(savedReplay());
        check(isAt("base:replay"), "a saved one has a page of its own");
        settle();
        picture("replay");
        click("watch");
        check(m_page.takeReplay().replay != nullptr, "and is read from its file");
        click("remove");
        check(isAt("base:replay"), "deleting it asks once more");
        click("remove");
        check(isAt("base:replays") && savedReplay().empty(), "then it is gone");
        key(SDLK_ESCAPE);
        check(isAt("base:main"), "and Escape goes back");
    }

    void testOptions() {
        Settings& tools = m_launcher.settings();
        tools.shows_world_editor = tools.shows_animation_maker = tools.shows_object_editor = false;
        settle();
        check(!hasRow("world_editor") && !hasRow("animation_maker") && !hasRow("object_editor") && hasRow("options"), "at first the main menu has no editors");
        picture("main_first");
        tools.shows_object_editor = true;
        m_launcher.settings().shows_world_editor = m_launcher.settings().shows_animation_maker = false;
        settle();
        check(!hasRow("world_editor") && !hasRow("animation_maker") && hasRow("object_editor"), "an editor that is switched off has no row");
        m_launcher.settings().shows_world_editor = m_launcher.settings().shows_animation_maker = true;
        settle();
        check(hasRow("world_editor") && hasRow("animation_maker"), "and has one again");
        click("options");
        check(isAt("base:options"), "a click opens the options");
        settle();
        picture("options");
        const int before = m_launcher.settings().aspect_ratio;
        clickValue("resolution");
        check(m_launcher.settings().aspect_ratio != before, "the resolution changes");
        clickValue("resolution");
        clickValue("graphics");
        check(m_launcher.settings().graphics_style == 1 && row("graphics").value == langText("settings.graphics.style.new"), "and the graphics");
        clickValue("graphics", 0.02f);
        check(m_launcher.settings().graphics_style == 0, "also back again");
        clickValue("music_race", 0.98f);
        check(m_launcher.settings().music_volume_race == 8 && row("music_race").value == "8", "the music in a race gets louder");
        clickValue("music_menu", 0.98f);
        check(m_launcher.settings().music_volume_menu == 0, "beyond the loudest it is silent, as in the original");
        clickValue("music_menu", 0.02f);
        check(m_launcher.settings().music_volume_menu == 10, "and the loudest again the other way");
        click("settings");
        check(m_launcher.settingsMenu().isOpen(), "the settings open from here");
        m_launcher.settingsMenu().close();
        const std::optional<SDL_FRect> back = m_page.hintRect(true);
        check(back.has_value(), "there is a hint for going back");
        mouse(back.value_or(SDL_FRect{}), 0.5f, SDL_BUTTON_LEFT);
        check(isAt("base:main"), "and a click on it does");
    }

    void testMultiplayer() {
        click("multiplayer");
        check(isAt("base:multiplayer") && rowOf("host") < 0 && rowOf("type") >= 0, "local play has the kind of race at once");
        settle();
        picture("multiplayer");
        clickValue("players");
        check(m_launcher.raceChoices().player_count == 2, "two players");
        clickValue("players", 0.01f);
        check(m_launcher.raceChoices().player_count == 1, "one again with the left bracket");
        clickValue("play");
        check(rowOf("host") >= 0 && rowOf("join") >= 0 && rowOf("type") < 0, "online there are Host and Join");
        settle();
        picture("multiplayer_online");
        clickValue("play");
        for (const GameMode mode : {GameMode::PED_HUNT, GameMode::THREE_LAPS, GameMode::TAG, GameMode::DEATHMATCH, GameMode::FREE_ROAM, GameMode::THRASH}) {
            clickValue("type");
            check(m_launcher.raceChoices().mode == mode, "each kind of race can be chosen");
            if (mode == GameMode::FREE_ROAM) {
                settle();
                picture("multiplayer_free_roam");
                click("go_on");
                click("options");
                check(rowOf("opponents") < 0 && rowOf("traffic") >= 0, "a free roam has cars, but no opponents");
                settle(2500);
                picture("thrash_free_roam");
                key(SDLK_ESCAPE);
                key(SDLK_ESCAPE);
            }
        }
    }

    void testThrash() {
        click("go_on");
        check(isAt("base:thrash"), "Continue opens the track's page");
        settle(2500);
        picture("thrash");
        click("options");
        check(rowOf("opponents") >= 0 && rowOf("bikes") < 0, "the options open below their row");
        mouse(m_page.rowRect(rowOf("opponents")), 0.2f, 0);
        settle(300);
        picture("thrash_options");
        std::set<int> opponents;
        for (int i = 0; i < 4; i++) {
            opponents.insert(m_launcher.raceChoices().computer_riders.count);
            clickValue("opponents");
        }
        check(opponents.size() == 4, "a click goes through all of them");
        while (row("opponents").has_left) {
            key(SDLK_LEFT);
        }
        check(m_launcher.raceChoices().computer_riders.count == 0, "keys stop at the first one");
        key(SDLK_LEFT);
        check(m_launcher.raceChoices().computer_riders.count == 0 && row("opponents").has_right, "and don't go on to the last");
        for (int i = 0; i < 3; i++) {
            key(SDLK_RIGHT);
        }
        testAmounts();
        scrollTo("more");
        click("more");
        check(isAt("base:race"), "all settings are one page further");
        settle();
        picture("more");
        key(SDLK_ESCAPE);
        key(SDLK_ESCAPE);
        check(isAt("base:thrash") && m_page.selectedRow() == rowOf("options"), "Escape closes the options first");
    }

    void testBikes() {
        click("bikes");
        check(isAt("base:bikes"), "the bikes have a page of their own");
        settle(600);
        picture("bikes");
        std::set<std::string> bikes;
        for (int i = 0; i < 12; i++) {
            bikes.insert(m_launcher.raceChoices().players[0].bike.text());
            clickValue("bike", 0.98f);
        }
        check(bikes.size() == 4, "level 1 has four bikes");
        const int rider = m_launcher.raceChoices().players[0].rider;
        clickValue("bike");
        check(m_launcher.raceChoices().players[0].rider != rider, "a click between the brackets is for the rider");
        const TextId bike = m_launcher.raceChoices().players[0].bike;
        clickValue("bike", 1.03f);
        check(m_launcher.raceChoices().players[0].bike != bike, "the outer half of a bracket can be clicked as well");
        clickValue("bike", -0.03f);
        check(m_launcher.raceChoices().players[0].bike == bike, "and so can that of the other one");
        mouse(m_page.valueRect(rowOf("bike")), -0.03f, 0);
        picture("bikes_bracket");
        for (int i = 0; i < 2; i++) {
            clickValue("bike", 0.98f);
        }
        picture("bikes_cruiser");
        key(SDLK_ESCAPE);
    }

    void testAmounts() {
        const auto vehicles = [&] { return rulesOf(m_launcher.raceChoices()).vehicles_per_km; };
        const auto people = [&] { return rulesOf(m_launcher.raceChoices()).people_per_km; };
        check(vehicles() == 1.5f && people() == 1, "a few vehicles and people at first");
        std::set<float> amounts;
        for (int i = 0; i < 4; i++) {
            clickValue("traffic");
            amounts.insert(vehicles());
        }
        check(amounts == std::set<float>{0, 1.5f, 5, 9}, "none, a few, some or heavy traffic");
        amounts.clear();
        for (int i = 0; i < 4; i++) {
            clickValue("people");
            amounts.insert(people());
        }
        check(amounts == std::set<float>{0, 1, 2.5f, 3}, "no, a few, some or lots of people");
        clickValue("traffic");
        clickValue("traffic");
        clickValue("people");
        check(vehicles() == 9 && people() == 2.5f, "heavy traffic with some people");
        clickValue("people");
        check(vehicles() == 5 && people() == 3, "lots of people make it some traffic");
        settle(300);
        picture("thrash_amounts");
        clickValue("traffic");
        check(vehicles() == 9 && people() == 2.5f, "and heavy traffic some people, as on the N64");
        // More than lots, from the page with all settings.
        clickValue("traffic");
        m_launcher.raceChoices().people_per_km = 25;
        for (int i = 0; i < 3; i++) {
            clickValue("traffic");
        }
        check(vehicles() == 9 && people() == 2.5f, "also when there were more than lots of people");
        testPolice();
    }

    // The original's amounts, and that lots of police and lots of opponents don't go together.
    void testPolice() {
        const auto police = [&] { return rulesOf(m_launcher.raceChoices()).police; };
        const auto opponents = [&] { return m_launcher.raceChoices().computer_riders.count; };
        check(police().most_riders == 1 && police().per_km == 0.2f && opponents() == 10, "a few cops at first, with lots of opponents");
        std::map<int, float> amounts;
        for (int i = 0; i < 4; i++) {
            clickValue("police");
            amounts[police().most_riders] = police().per_km;
        }
        check(amounts == std::map<int, float>{{0, 0.0f}, {1, 0.2f}, {2, 0.25f}, {3, 1.0f}}, "no, a few, some or too many cops");
        check(opponents() == 7, "too many cops make it some opponents");
        clickValue("opponents");
        check(opponents() == 10 && police().most_riders == 1, "a few cops go with lots of opponents");
        clickValue("police");
        clickValue("police");
        check(opponents() == 7 && police().most_riders == 3, "too many don't");
        settle(300);
        picture("thrash_police");
        clickValue("opponents");
        check(opponents() == 10 && police().most_riders == 2, "and lots of opponents make it some cops, as on the N64");
    }

    // On the first page, with a race to the finish chosen, and back to it.
    void testCopMode() {
        key(SDLK_ESCAPE);
        const std::string bike = m_launcher.raceChoices().players[0].bike.text();
        clickValue("style");
        clickValue("style");
        const RaceRules rules = rulesOf(m_launcher.raceChoices());
        check(rules.mode == GameMode::COP && rules.level == RaceLevel::COP, "the third style is Cop mode, with its own level");
        check(m_launcher.raceChoices().players[0].bike.text() == "base:bike_police_sport", "there one rides the police's sports bike");
        settle();
        picture("cop_mode_type");
        click("go_on");
        std::set<std::string> tracks;
        for (int i = 0; i < 8; i++) {
            tracks.insert(m_launcher.raceChoices().track.text());
            clickValue("race");
        }
        check(tracks.size() == 5, "on five roads");
        settle(600);
        picture("cop_mode");
        click("options");
        std::set<int> opponents;
        for (int i = 0; i < 4; i++) {
            opponents.insert(m_launcher.raceChoices().computer_riders.count);
            clickValue("opponents");
        }
        check(opponents == std::set<int>{4, 7, 10}, "never without opponents");
        key(SDLK_ESCAPE);
        click("bikes");
        std::set<std::string> riders;
        for (int i = 0; i < 7; i++) {
            key(SDLK_UP);
            riders.insert(std::to_string(m_launcher.raceChoices().players[0].rider));
        }
        check(riders.size() == 5, "two men and three women have a uniform");
        clickValue("bike", 0.98f);
        check(m_launcher.raceChoices().players[0].bike.text() == "base:bike_police_sport", "and there is one bike");
        settle(600);
        picture("cop_mode_bikes");
        key(SDLK_ESCAPE);
        clickValue("level");
        const RaceRules normal = rulesOf(m_launcher.raceChoices());
        check(normal.mode == GameMode::THRASH && normal.level == RaceLevel::LEVEL_1, "another level is a race again");
        check(m_launcher.raceChoices().players[0].bike.text() == bike, "with the bike from before");
    }

    // On the first page, with a race to the finish chosen; leaves the ped hunt chosen.
    void testPedHunt() {
        key(SDLK_ESCAPE);
        clickValue("type");
        const RaceRules rules = rulesOf(m_launcher.raceChoices());
        check(rules.mode == GameMode::PED_HUNT && rules.people_per_km == 6 && rules.vehicles_per_km == 0, "a ped hunt has its own crowd and no traffic");
        settle();
        picture("ped_hunt_type");
        click("go_on");
        settle(600);
        picture("ped_hunt");
        click("options");
        check(rowOf("traffic") < 0 && rowOf("people") < 0 && rowOf("police") < 0 && rowOf("opponents") >= 0, "and no choice of them on the game's own pages");
        key(SDLK_ESCAPE);
        key(SDLK_ESCAPE);
    }

    void testAllTracks() {
        std::set<std::string> tracks;
        std::set<std::string> levels;
        for (int level = 0; level < 8; level++) {
            levels.insert(row("level").value);
            const std::string first = m_launcher.raceChoices().track.text();
            do {
                tracks.insert(m_launcher.raceChoices().track.text());
                clickValue("race");
            } while (m_launcher.raceChoices().track.text() != first && tracks.size() < 100);
            check(shopLevel(m_launcher.raceChoices().players[0].bike) == raceLevel(m_launcher.raceChoices()), "the bike is one of the level's");
            clickValue("level");
        }
        check(levels.size() == 8 && tracks.size() == 53, "seven levels and Cop mode with 53 roads: all but the arenas");
        testCopMode();
        testPedHunt();
        clickValue("type");
        click("go_on");
        std::set<std::string> arenas;
        for (int i = 0; i < 5; i++) {
            arenas.insert(m_launcher.raceChoices().track.text());
            clickValue("race");
        }
        check(arenas.size() == 5, "and five arenas");
        settle(600);
        picture("arena");
        m_launcher.reopen();
        click("start");
        check(m_launcher.result() == LauncherResult::START_GAME, "Go race! starts the race");
        m_launcher.reopen();
        m_page.beginLoading();
        settle(300);
        picture("loading");
        m_page.endLoading();
        check(m_page.isLoadingShown(), "a page covers the loading");
        picture("loading_done");
        settle(3500);
        m_page.update(SDL_GetTicksNS());
        check(!m_page.isLoadingShown(), "and goes on by itself");
        key(SDLK_ESCAPE);
    }

    template <typename Condition>
    bool wait(const Condition& is_done) {
        bool is_now = is_done();
        for (int i = 0; i < 1000 && !is_now; i++) {
            m_page.update(SDL_GetTicksNS());
            SDL_Delay(5);
            is_now = is_done();
        }
        return is_now;
    }

    // Alone, from the first page to the race and back.
    void testOnline() {
        m_launcher.settings().host_for_network = false;
        m_launcher.settings().host_port = 18799;
        clickValue("play");
        click("join");
        wait([&] { return isAt("base:join"); });
        check(isAt("base:join") && rowOf("address") >= 0 && rowOf("none") >= 0, "Join looks for games, and has a place for an address");
        settle(600);
        picture("online_join");
        key(SDLK_ESCAPE);
        click("host");
        check(isAt("base:hosting") && m_page.online() != nullptr, "Host waits for players");
        check(wait([&] { return row("start").kind == RowKind::ACTION; }) && m_page.selectedRow() == rowOf("start"), "and can start now");
        settle(600);
        picture("online_waiting");
        click("start");
        check(isAt("base:online_race"), "then comes the kind of race");
        settle();
        picture("online_race");
        click("go_on");
        check(isAt("base:thrash") && rowOf("bikes") < 0, "and the track, without the bikes");
        settle(2500);
        picture("online_thrash");
        click("start");
        check(wait([&] { return isAt("base:pick"); }) && rowOf("ready") >= 0, "then everybody picks a bike");
        settle();
        picture("online_pick");
        key(SDLK_ESCAPE);
        check(wait([&] { return isAt("base:thrash"); }), "the host can still go back");
        click("start");
        wait([&] { return isAt("base:pick"); });
        click("ready");
        check(isAt("base:waiting") || !isAt("base:pick"), "whoever is ready waits for the others");
        check(wait([&] { return m_page.takeStart(); }), "once all are ready the race begins");
        m_page.raceLeft(nullptr);
        check(wait([&] { return !m_page.online()->client().world().is_running && isAt("base:thrash"); }), "after it the host chooses the next one");
        key(SDLK_ESCAPE);
        key(SDLK_ESCAPE);
        check(isAt("base:hosting"), "back to where one waits");
        key(SDLK_ESCAPE);
        check(m_page.online() != nullptr && m_page.selectedRow() == rowOf("leave"), "from there Escape only goes to the row that ends it");
        key(SDLK_ESCAPE);
        check(wait([&] { return isAt("base:multiplayer"); }) && m_page.online() == nullptr, "and then ends it");
        clickValue("play");
    }

    void testBack() {
        mouse(m_page.rowRect(1), 0.2f, SDL_BUTTON_RIGHT);
        check(isAt("base:main"), "a right click goes back");
        key(SDLK_ESCAPE);
        check(!m_page.isOpen() && m_launcher.result() == LauncherResult::OPEN, "and Escape to the launcher");
    }

    SDL_Window* m_window;
    SDL_Renderer* m_renderer;
    std::vector<std::string> m_heard;  // the sounds
    std::string m_folder;
    Launcher m_launcher;
    RacePage& m_page;
};

}  // namespace

// Beside the program, so it has to be one that no other test uses.
void writeRaces(const std::string& rom_path) {
    std::ifstream rom(rom_path, std::ios::binary);
    const std::optional<Assets> assets = loadAssets(std::vector<std::uint8_t>(std::istreambuf_iterator<char>(rom), {}));
    const std::shared_ptr<const TrackPath> path = raceContent(*assets).tracks.find(*TextId::parse("base:track_milk_run"))->path;
    WorldFile world;
    WorldRace race;
    race.name = "Night Shift";
    for (const float dist : {100.0f, 1200.0f, 2400.0f}) {
        int node = 0;
        float t = 0;
        RR_pathPlaceAt(*path, dist, 0, node, t);
        const Vec2f at = RR_bezier2Point(path->nodeCurve(node), t);
        race.points.push_back({at.x, at.y, 0});
    }
    race.in_big_game = true;
    race.riders = 4;
    race.aggression = 2.0f;
    race.police = 2;
    race.weather = Weather{.rain = 0.5f, .clouds = 1};
    race.sun_height = -24.0f;
    world.races.push_back(race);
    WorldRace other;
    other.points = race.points;
    other.name = "Boss Run";
    other.level = WorldRace::CUSTOM_LEVEL;
    other.bike_level = 4;
    world.races.push_back(other);
    other.name = "Round We Go";
    other.level = 1;
    other.bike_level.reset();
    other.is_circuit = true;
    world.races.push_back(other);
    const std::filesystem::path folder = std::filesystem::path(SDL_GetBasePath()) / "mods/my_races";
    std::filesystem::create_directories(folder);
    std::ofstream(folder / "mod.json") << R"({ "id": "my_races", "version": 1, "name": "My races" })";
    std::ofstream(folder / "world.json") << writeWorld(world);
}

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);  // so that a crash hides nothing
    const bool only_mods = argc == 5 && std::string(argv[4]) == "mods", only_maps = argc == 5 && std::string(argv[4]) == "maps", only_races = argc == 5 && std::string(argv[4]) == "races";
    if (argc != 4 && !only_mods && !only_maps && !only_races) {
        std::printf("usage: menu_test <your ROM> <empty folder> <art folder> [mods]\n");
        return 2;
    }
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy");
    SDL_SetHint(SDL_HINT_RENDER_DRIVER, "software");
    SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy");
    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;
    if (!SDL_Init(SDL_INIT_VIDEO) || !SDL_CreateWindowAndRenderer("test", 1280, 720, 0, &window, &renderer)) {
        std::printf("FAIL  SDL: %s\n", SDL_GetError());
        return 1;
    }
    addLogListener([](const LogRecord& record) {
        if (record.level >= LOG_LEVEL_WARNING) {
            s_warnings.emplace_back(record.message);
            std::printf("      %s\n", s_warnings.back().c_str());
        }
    });
    check(loadLanguages(LANG_FOLDER).empty(), "the shipped languages load");
    {
        const std::string settings_path = std::string(argv[2]) + "/settings.txt";
        SDL_RemovePath(settings_path.c_str());
        Settings settings;
        settings.rom_path = argv[1];
        settings.shows_world_editor = settings.shows_object_editor = settings.shows_animation_maker = true;  // off for players at first
        saveSettings(settings_path, settings);
        if (only_races) {
            writeRaces(argv[1]);
        }
        MenuTest test(window, renderer, settings_path, argv[2], argv[3]);
        only_races ? test.runRaces() : only_maps ? test.runMaps() : only_mods ? test.runMods() : test.run();
        SDL_RemovePath(settings_path.c_str());
    }
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    std::printf("%d failed\n", s_failures);
    return s_failures == 0 ? 0 : 1;
}
