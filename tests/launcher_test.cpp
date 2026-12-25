// Runs the launcher without a visible window: sends it input, checks what it
// does, and saves pictures of it at several window shapes.
//
//   launcher_test <your ROM> <empty folder for pictures and test files> [art folder]

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "core/json.hpp"
#include "core/lang.hpp"
#include "crash_message.hpp"
#include "debug/log.hpp"
#include "languages.hpp"
#include "launcher.hpp"

namespace {

int s_failures = 0;

void check(bool passed, const char* what) {
    std::printf("%s  %s\n", passed ? "ok  " : "FAIL", what);
    s_failures += passed ? 0 : 1;
}

void pressKey(Launcher& launcher, SDL_Keycode key, bool repeat = false) {
    SDL_Event event = {};
    event.type = SDL_EVENT_KEY_DOWN;
    event.key.key = key;
    event.key.scancode = SDL_GetScancodeFromKey(key, nullptr);
    event.key.repeat = repeat;
    launcher.handleEvent(event);
}

void pressGamepad(Launcher& launcher, SDL_GamepadButton button) {
    SDL_Event event = {};
    event.type = SDL_EVENT_GAMEPAD_BUTTON_DOWN;
    event.gbutton.button = static_cast<Uint8>(button);
    launcher.handleEvent(event);
}

void pushStick(Launcher& launcher, Sint16 value, SDL_GamepadAxis axis = SDL_GAMEPAD_AXIS_LEFTY) {
    SDL_Event event = {};
    event.type = SDL_EVENT_GAMEPAD_AXIS_MOTION;
    event.gaxis.axis = static_cast<Uint8>(axis);
    event.gaxis.value = value;
    launcher.handleEvent(event);
}

// `across` is where in the rectangle: 0 = left end, 1 = right end. Button 0 only moves there.
void mouseTo(Launcher& launcher, SDL_Window* window, const SDL_FRect& rect, float across, Uint8 button) {
    int height = 0;
    SDL_GetWindowSize(window, nullptr, &height);
    const float x = (rect.x + rect.w * across) * height / 1080.0f;
    const float y = (rect.y + rect.h / 2) * height / 1080.0f;
    SDL_Event event = {};
    if (button == 0) {
        event.type = SDL_EVENT_MOUSE_MOTION;
        event.motion.x = x;
        event.motion.y = y;
    } else {
        event.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
        event.button.button = button;
        event.button.x = x;
        event.button.y = y;
    }
    launcher.handleEvent(event);
}

void mouseToRow(Launcher& launcher, SDL_Window* window, int row, Uint8 button) {
    mouseTo(launcher, window, launcher.rowRect(row), 0.25f, button);
}

void dropFile(Launcher& launcher, const std::string& path) {
    SDL_Event event = {};
    event.type = SDL_EVENT_DROP_FILE;
    event.drop.data = path.c_str();
    launcher.handleEvent(event);
}

void savePicture(Launcher& launcher, SDL_Window* window, SDL_Renderer* renderer, int width, int height,
                 const std::string& path) {
    SDL_SetWindowSize(window, width, height);
    SDL_SyncWindow(window);
    SDL_PumpEvents();
    launcher.draw(1.3f);
    SDL_Surface* picture = SDL_RenderReadPixels(renderer, nullptr);
    check(picture != nullptr && picture->w == width && SDL_SavePNG(picture, path.c_str()), path.c_str());
    SDL_DestroySurface(picture);
}

// The same ROM in another byte order: swaps bytes within each group.
void writeSwapped(const std::string& from, const std::string& to, size_t group) {
    size_t size = 0;
    auto* bytes = static_cast<Uint8*>(SDL_LoadFile(from.c_str(), &size));
    for (size_t i = 0; bytes != nullptr && i + group <= size; i += group) {
        std::reverse(bytes + i, bytes + i + group);
    }
    SDL_SaveFile(to.c_str(), bytes, size);
    SDL_free(bytes);
}

void savePlainPng(const std::string& path, int width, int height, Uint8 red, Uint8 green, Uint8 blue) {
    SDL_Surface* picture = SDL_CreateSurface(width, height, SDL_PIXELFORMAT_RGBA32);
    SDL_FillSurfaceRect(picture, nullptr, SDL_MapSurfaceRGB(picture, red, green, blue));
    SDL_SavePNG(picture, path.c_str());
    SDL_DestroySurface(picture);
}

bool pixelIs(SDL_Renderer* renderer, int x, int y, Uint8 red, Uint8 green, Uint8 blue) {
    SDL_Surface* screen = SDL_RenderReadPixels(renderer, nullptr);
    Uint8 r = 0, g = 0, b = 0;
    SDL_ReadSurfacePixel(screen, x, y, &r, &g, &b, nullptr);
    SDL_DestroySurface(screen);
    return std::abs(r - red) < 4 && std::abs(g - green) < 4 && std::abs(b - blue) < 4;
}

void testOwnArt(SDL_Window* window, SDL_Renderer* renderer, const std::string& settings, const std::string& folder) {
    const std::string art = folder + "/art";
    const std::string background = art + "/launcher_background.png";
    const std::string title = art + "/title.png";
    SDL_CreateDirectory(art.c_str());
    savePlainPng(background, 640, 360, 20, 40, 90);
    savePlainPng(title, 300, 100, 30, 200, 60);
    for (const SDL_Point size : {SDL_Point{1280, 720}, SDL_Point{1024, 768}, SDL_Point{2560, 1080}}) {
        Launcher launcher(window, renderer, settings, art);
        savePicture(launcher, window, renderer, size.x, size.y, folder + "/own_art_" + std::to_string(size.x) + ".png");
        check(pixelIs(renderer, size.x - 2, 1, 20, 40, 90) && pixelIs(renderer, 1, size.y - 2, 20, 40, 90),
              "own background fills the window");
        check(pixelIs(renderer, 200 * size.y / 1080, 200 * size.y / 1080, 30, 200, 60), "own title is shown");
    }
    SDL_SaveFile(title.c_str(), "not a picture", 13);
    {
        Launcher launcher(window, renderer, settings, art);
        check(!launcher.message().empty(), "a broken picture is reported");
    }
    SDL_RemovePath(background.c_str());
    SDL_RemovePath(title.c_str());
    SDL_RemovePath(art.c_str());
}

void turnWheel(Launcher& launcher, float up) {
    SDL_Event event = {};
    event.type = SDL_EVENT_MOUSE_WHEEL;
    event.wheel.y = up;
    launcher.handleEvent(event);
}

// The tab with a switch for each of the original's bugs.
void testBugs(Launcher& launcher, SDL_Window* window, const std::function<void(const std::string&)>& savePage) {
    SettingsMenu& menu = launcher.settingsMenu();
    const OriginalBugs& bugs = launcher.settings().bugs;
    const auto click = [&](const std::string& label) {
        menu.scrollTo(menu.findRow(label));
        mouseTo(launcher, window, menu.valueRect(menu.findRow(label)), 0.3f, SDL_BUTTON_LEFT);
    };
    const auto count = [&] { return std::ranges::count_if(ORIGINAL_BUGS, [&](const auto& info) { return bugs.has(info.bug); }); };
    mouseTo(launcher, window, menu.tabRect(TAB_BUGS), 0.5f, SDL_BUTTON_LEFT);
    check(menu.tab() == TAB_BUGS && bugs == OriginalBugs::defaults(), "the bugs start as they are by default");
    check(!bugs.has(OriginalBug::POLICE_LIGHTS_FROZEN), "police lights blink unless somebody freezes them");
    savePage("tab_bugs");

    bool each_alone = true;
    for (const OriginalBugInfo& info : ORIGINAL_BUGS) {
        const OriginalBugs before = bugs;
        click(langText("bugs." + settingName(info.bug)));
        each_alone = each_alone && (bugs.bits() ^ before.bits()) == std::uint64_t(1) << static_cast<int>(info.bug);
        click(langText("bugs." + settingName(info.bug)));
        each_alone = each_alone && bugs == before;
    }
    check(each_alone, "each bug has a switch that changes it alone");
    savePage("tab_bugs_end");

    click("All fixed");
    check(count() == 0, "All fixed turns every bug off");
    click("All like the original");
    check(count() == static_cast<long>(std::size(ORIGINAL_BUGS)), "All like the original turns every bug on");

    for (int i = 0; i < 30; i++) {
        turnWheel(launcher, -1);
    }
    const SDL_FRect last = menu.rowRect(menu.findRow(langText("bugs.rider_shadow_not_turned")));
    check(last.y > 100 && last.y + last.h < 960, "the wheel scrolls to the end");
    mouseTo(launcher, window, menu.scrollBarRect(), 0.5f, SDL_BUTTON_LEFT);
    SDL_Event drag = {};
    drag.type = SDL_EVENT_MOUSE_MOTION;
    drag.motion.state = SDL_BUTTON_LMASK;
    launcher.handleEvent(drag);
    check(menu.rowRect(0).y > 100, "the scroll bar can be dragged back to the start");
    pressKey(launcher, SDLK_UP);
    for (int i = 0; i < 60 && menu.selectedRow() != menu.findRow("Frozen police lights"); i++) {
        pressKey(launcher, SDLK_DOWN);
    }
    const SDL_FRect selected = menu.rowRect(menu.selectedRow());
    check(selected.y > 100 && selected.y + selected.h < 960, "the selected bug is always in sight");
    pressKey(launcher, SDLK_LEFT);
    check(!bugs.has(OriginalBug::POLICE_LIGHTS_FROZEN), "keys change a bug");
}

// Its rows by mouse, keys and gamepad.
void testRacePage(Launcher& launcher, SDL_Window* window, SDL_Renderer* renderer, const std::string& folder) {
    RacePage& page = launcher.racePage();
    const RaceChoices& choices = launcher.raceChoices();
    const auto rowOf = [&](const char* key) { return findRow(page.rows(), langText(key)); };
    const auto click = [&](const char* key, float across) { mouseTo(launcher, window, page.valueRect(rowOf(key)), across, SDL_BUTTON_LEFT); };
    const auto savePage = [&](const std::string& name) {
        for (const SDL_Point size : {SDL_Point{1280, 720}, SDL_Point{1024, 768}, SDL_Point{1920, 1080}, SDL_Point{3840, 2160}}) {
            savePicture(launcher, window, renderer, size.x, size.y, folder + "/" + name + "_" + std::to_string(size.x) + ".png");
        }
        SDL_SetWindowSize(window, 1280, 720);
        SDL_SyncWindow(window);
    };
    check(choices.track.text() == "base:track_milk_run" && choices.player_count == 1, "it begins with the first track, alone");
    check(page.rows()[rowOf("race.mode")].kind == RowKind::UNUSABLE, "a road has no laps");
    savePage("race_page");

    std::set<std::string> tracks;
    std::set<std::string> untranslated;
    int circuits = 0;
    do {
        tracks.insert(choices.track.text());
        const MenuRow row = page.rows()[rowOf("race.track")];
        if (row.value.starts_with("track.")) {
            untranslated.insert(row.value);
        }
        if (page.rows()[rowOf("race.mode")].kind == RowKind::CHOICE) {
            circuits++;
            check(choices.mode != GameMode::THRASH, "a circuit has laps");
        } else if (choices.mode != GameMode::THRASH) {
            check(false, "a road goes to the finish");
        }
        click("race.track", 0.5f);
    } while (choices.track.text() != "base:track_milk_run" && tracks.size() < 100);
    check(tracks.size() == 58 && circuits == 5 && untranslated.empty(), "all 58 tracks, 5 of them circuits, all with a name");
    click("race.track", 0.01f);
    check(choices.track.text() == "base:track_terminal_ride", "the left arrow goes back, round to the last");

    mouseTo(launcher, window, page.rowRect(rowOf("race.bike")), 0.2f, 0);
    std::set<std::string> bikes;
    for (int i = 0; i < 40; i++) {
        bikes.insert(choices.players[0].bike.text());
        pressKey(launcher, SDLK_RIGHT);
    }
    check(bikes.size() == 24, "24 bikes, none of the police's");

    RaceChoices bikes_only;
    bikes_only.players[0].bike = *TextId::parse("base:bike_dumoto_500");
    bikes_only.players[1].bike = *TextId::parse("base:bike_hammerhead");
    bikes_only.players[2].bike = *TextId::parse("base:bike_scootster_125");
    check(raceLevel(bikes_only) == RaceLevel::LEVEL_1, "the level follows the bike");
    bikes_only.player_count = 3;
    check(raceLevel(bikes_only) == RaceLevel::INSANITY, "or the fastest of several");
    bikes_only.players[1].bike = bikes_only.players[2].bike;
    check(raceLevel(bikes_only) == RaceLevel::LEVEL_1, "a scooter is the slowest");
    bikes_only.level = RaceLevel::LEVEL_3;
    check(raceLevel(bikes_only) == RaceLevel::LEVEL_3, "a chosen level stays");
    check(!choices.level, "the level is automatic at first");
    std::set<std::string> levels;
    for (int i = 0; i < 8; i++) {
        levels.insert(page.rows()[rowOf("race.level")].value);
        click("race.level", 0.5f);
    }
    check(levels.size() == 8 && !choices.level, "automatic and 7 levels to choose from");
    check(choices.physics == PhysicsChoice{25}, "25 steps a second at first");
    bool are_in_order = true;
    for (const PhysicsChoice next : {PhysicsChoice{30}, {40}, {50}, {60}, {60, true}, {17}, {20}, {25}}) {
        click("race.physics", 0.5f);
        are_in_order &= choices.physics == next;
        if (next.has_n64_jumps) {
            savePage("race_page_n64_jumps");
        }
    }
    check(are_in_order, "30, 40, 50, 60, 60 with N64 jumps, 17, 20 and 25 again to choose from");
    savePage("race_page_physics");
    check(choices.handling == Handling::ORIGINAL, "it handles like the N64 at first");
    click("race.handling", 0.5f);
    check(choices.handling == Handling::QUICK, "or quickly");
    savePage("race_page_handling");
    click("race.handling", 0.5f);
    mouseTo(launcher, window, page.rowRect(rowOf("race.bike")), 0.2f, 0);

    pressGamepad(launcher, SDL_GAMEPAD_BUTTON_DPAD_UP);
    check(page.selectedRow() == rowOf("race.players"), "the gamepad moves too");
    pressGamepad(launcher, SDL_GAMEPAD_BUTTON_DPAD_RIGHT);
    pressGamepad(launcher, SDL_GAMEPAD_BUTTON_DPAD_RIGHT);
    check(choices.player_count == 3 && page.selectedRow() == rowOf("race.players"), "three players, and the row stays selected");
    click("race.screen", 0.3f);
    check(choices.has_own_windows, "a window for each");
    click("race.player_shown", 0.3f);
    click("race.device", 0.01f);
    click("race.rider", 0.3f);
    check(choices.players[1].device == DEVICE_COUNT - 1 && choices.players[1].rider == 2 && choices.players[0].rider == 0, "each player has choices of his own");
    savePage("race_page_players");
    click("race.device", 0.3f);
    mouseTo(launcher, window, page.closeRect(), 0.5f, SDL_BUTTON_LEFT);
    check(!page.isOpen(), "the cross closes the page");
    mouseToRow(launcher, window, 0, SDL_BUTTON_LEFT);
    mouseTo(launcher, window, page.rowRect(2), 0.5f, SDL_BUTTON_RIGHT);
    check(!page.isOpen(), "and right click");
    mouseToRow(launcher, window, 0, SDL_BUTTON_LEFT);
    check(choices.player_count == 3, "the choices are still there");
    mouseTo(launcher, window, page.rowRect(rowOf("race.start")), 0.2f, SDL_BUTTON_LEFT);
    check(launcher.result() == LauncherResult::START_GAME, "Ride starts the race");
    launcher.reopen();
    pressKey(launcher, SDLK_ESCAPE);
    check(!page.isOpen() && launcher.result() == LauncherResult::OPEN, "Escape goes back to the first screen");
}

// Two windows of the program host and join on this PC, for real but for the race itself.
void testOnlinePage(Launcher& launcher, SDL_Window* window, SDL_Renderer* renderer, const std::string& folder) {
    RacePage& page = launcher.racePage();
    const auto rowOf = [&](RacePage& of, const char* key) { return findRow(of.rows(), langText(key)); };
    const auto click = [&](const char* key, float across) { mouseTo(launcher, window, page.valueRect(rowOf(page, key)), across, SDL_BUTTON_LEFT); };
    const auto type = [&](const char* text) {
        SDL_Event event = {};
        event.type = SDL_EVENT_TEXT_INPUT;
        event.text.windowID = SDL_GetWindowID(window);
        event.text.text = text;
        launcher.handleEvent(event);
    };
    const auto draw = [&](const std::string& name) {
        savePicture(launcher, window, renderer, 1024, 768, folder + "/" + name + "_4x3.png");
        savePicture(launcher, window, renderer, 1920, 1080, folder + "/" + name + "_16x9.png");
        SDL_SetWindowSize(window, 1280, 720);
        SDL_SyncWindow(window);
    };
    pressKey(launcher, SDLK_RETURN);
    check(page.isOpen() && page.online() == nullptr && rowOf(page, "race.host") < 0, "at first everybody plays on this PC, without a network");
    while (launcher.raceChoices().player_count != 1) {
        click("race.players", 0.5f);
    }
    click("race.play", 0.5f);
    draw("online_host");
    check(!SDL_TextInputActive(window), "nobody types yet");
    click("race.name", 0.3f);
    check(SDL_TextInputActive(window), "one types when a text's row is chosen");
    pressKey(launcher, SDLK_W);  // moves in menus, but not here
    type("w");
    type("Ann\xC3\xA9");
    pressKey(launcher, SDLK_BACKSPACE);
    check(launcher.raceChoices().players[0].name == "wAnn" && page.selectedRow() == rowOf(page, "race.name"), "a name is typed, and Backspace takes a whole letter");
    SDL_SetClipboardText("  Annabel\n");
    mouseTo(launcher, window, page.rowRect(rowOf(page, "race.name")), 0.97f, SDL_BUTTON_LEFT);
    check(launcher.raceChoices().players[0].name == "Annabel", "a click on Paste takes the clipboard");
    SDL_SetClipboardText("18764");
    click("race.port", 0.3f);
    SDL_Event paste = {};
    paste.type = SDL_EVENT_KEY_DOWN;
    paste.key.key = SDLK_V;
    paste.key.mod = SDL_KMOD_LCTRL;
    launcher.handleEvent(paste);
    check(launcher.settings().host_port == 18764, "so does Ctrl+V");
    pressKey(launcher, SDLK_DOWN);
    check(!SDL_TextInputActive(window) && page.selectedRow() == rowOf(page, "race.open_to"), "the arrows leave the text");
    if (launcher.settings().host_for_network) {
        click("race.open_to", 0.3f);  // or Windows' firewall would ask
    }
    check(!launcher.settings().host_for_network, "only for this PC");
    click("race.host", 0.1f);
    check(page.online() != nullptr && page.online()->isHost(), "the game is open");

    // The other window.
    Settings other_settings;
    other_settings.player_name = "Bob";
    other_settings.join_address = "127.0.0.1:18764";
    WindowPlace place(window, renderer);
    RacePage other(place, other_settings, folder + "/other_settings.txt");
    other.open(launcher.settings().rom_path);
    const auto wait = [&](const auto& is_done) {
        for (int i = 0; i < 800 && !is_done(); i++) {
            page.update(SDL_GetTicksNS());
            other.update(SDL_GetTicksNS());
            SDL_Delay(5);
        }
        return is_done();
    };
    const auto change = [](RacePage& of, const char* key, int direction) { of.rows()[findRow(of.rows(), langText(key))].change(direction); };
    change(other, "race.play", -1);
    change(other, "race.join", 1);
    check(wait([&] { return page.online()->client().players().size() == 2 && other.online() != nullptr && other.online()->client().players().size() == 2; }),
          "both see each other's names");
    draw("online_lobby");
    click("race.track", 0.5f);
    const TextId track = launcher.raceChoices().track;
    check(wait([&] { return other.online()->client().world().track == track; }) && other.rows()[findRow(other.rows(), langText("race.track"))].kind == RowKind::UNUSABLE,
          "the other sees the track, and can't change it");
    pressKey(launcher, SDLK_ESCAPE);
    check(page.online() != nullptr && page.selectedRow() == rowOf(page, "race.stop_hosting"), "Escape only goes to the last row");
    click("race.start", 0.1f);
    bool host_starts = false, other_starts = false;
    check(wait([&] {
              host_starts |= page.takeStart();
              other_starts |= other.takeStart();
              return host_starts && other_starts;
          }),
          "Ride starts the race for both");
    check(page.online()->client().localRiders()[0] != other.online()->client().localRiders()[0], "each with a rider of his own");
    page.raceLeft();
    check(wait([&] { return !other.online()->client().world().is_running; }) && other.online()->isConnected(), "the host ends the race, and all are back on the page");
    page.takeStart();
    other.takeStart();
    pressKey(launcher, SDLK_ESCAPE);
    pressKey(launcher, SDLK_ESCAPE);
    check(page.online() == nullptr && page.isOpen(), "Escape on the last row ends it");
    check(wait([&] { return other.online() == nullptr; }) && other.isOpen(), "and the other is told");
    launcher.reopen();
    click("race.play", 0.5f);
    draw("online_join");
    click("race.address", 0.3f);
    for (int i = 0; i < 30; i++) {
        pressKey(launcher, SDLK_BACKSPACE);
    }
    type("nowhere");
    click("race.join", 0.1f);
    check(page.online() == nullptr, "a wrong address is told at once");
    draw("online_wrong_address");
    pressKey(launcher, SDLK_ESCAPE);
    check(!page.isOpen() && !SDL_TextInputActive(window), "Escape closes the page");
}

// Two programs beside each other, each with its own idea of the settings.
void testTwoPrograms(const std::string& folder) {
    const std::string file = folder + "/two_programs.txt";
    const std::string same_file = folder + "//two_programs.txt";  // the other program's
    Settings first;
    saveSettings(file, first);
    first = loadSettings(file);
    Settings second = loadSettings(same_file);
    second.volume = 3;
    saveSettings(same_file, second);
    first.player_name = "Ann";
    saveSettings(file, first);
    second.rumble = false;
    saveSettings(same_file, second);
    const Settings both = loadSettings(file);
    check(both.volume == 3 && both.player_name == "Ann" && !both.rumble, "two programs keep each other's settings");
    SDL_RemovePath(file.c_str());
}

void testSettings(SDL_Window* window, SDL_Renderer* renderer, const std::string& settings,
                  const std::string& folder, const std::string& art) {
    constexpr int MAIN_SETTINGS = 2;
    enum { KEYS_LEFT, KEYS_RIGHT, GAMEPAD };
    Settings expected;
    {
        Launcher launcher(window, renderer, settings, art);
        SettingsMenu& menu = launcher.settingsMenu();
        const Settings& now = launcher.settings();
        const auto clickValue = [&](const char* label, float across) {
            mouseTo(launcher, window, menu.valueRect(menu.findRow(label)), across, SDL_BUTTON_LEFT);
        };
        const auto savePage = [&](const std::string& name) {
            savePicture(launcher, window, renderer, 1024, 768, folder + "/" + name + "_4x3.png");
            savePicture(launcher, window, renderer, 1920, 1080, folder + "/" + name + "_16x9.png");
        };

        mouseToRow(launcher, window, MAIN_SETTINGS, SDL_BUTTON_LEFT);
        check(menu.isOpen() && menu.tab() == TAB_GAMEPLAY, "clicking Settings opens Gameplay");
        savePage("tab_gameplay");
        mouseTo(launcher, window, menu.rowRect(3), 0.5f, SDL_BUTTON_RIGHT);
        check(!menu.isOpen() && launcher.selectedRow() == MAIN_SETTINGS, "right click goes back");
        pressKey(launcher, SDLK_RETURN);
        mouseTo(launcher, window, menu.closeRect(), 0.5f, SDL_BUTTON_LEFT);
        check(!menu.isOpen(), "the cross closes it");
        pressKey(launcher, SDLK_RETURN);

        pressKey(launcher, SDLK_E);
        check(menu.tab() == TAB_GRAPHICS, "E is the next tab");
        pressGamepad(launcher, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER);
        pressGamepad(launcher, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER);
        check(menu.tab() == TAB_ABOUT, "the left shoulder button goes back a tab, round the end");
        savePage("tab_about");
        pressKey(launcher, SDLK_DOWN);
        pressKey(launcher, SDLK_RETURN);
        mouseTo(launcher, window, menu.rowRect(0), 0.5f, SDL_BUTTON_LEFT);
        check(menu.tab() == TAB_ABOUT && menu.selectedRow() == -1, "About has nothing to select");
        pressGamepad(launcher, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER);
        check(menu.tab() == TAB_MODS && menu.selectedRow() == 0, "Mods is before it");
        savePage("tab_mods");
        pressGamepad(launcher, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER);
        pressKey(launcher, SDLK_UP);
        pressKey(launcher, SDLK_RIGHT);
        check(menu.tab() == TAB_GAMEPLAY && menu.selectedRow() == -1, "left and right on the tab bar change the tab");
        pressKey(launcher, SDLK_DOWN);
        check(menu.selectedRow() == 0, "down leaves the tab bar");

        clickValue("Background input", 0.5f);
        check(now.background_input, "clicking a setting changes it");
        pressKey(launcher, SDLK_RIGHT, true);
        check(now.background_input, "holding right doesn't flick it");
        clickValue("Save state slots", 0.02f);
        check(now.save_slots == SAVE_SLOTS_MAX - 1, "the left arrow goes back");
        clickValue("Save state slots", 0.5f);
        clickValue("Save state slots", 0.5f);
        check(now.save_slots == 1, "past the last is the first");
        const Settings before = now;
        for (const char* label : {"Language", "Check for updates", "Discord", "Discord rich presence"}) {
            clickValue(label, 0.5f);
        }
        check(now == before && menu.isOpen(), "what can't be used yet does nothing");

        mouseTo(launcher, window, menu.tabRect(TAB_GRAPHICS), 0.5f, SDL_BUTTON_LEFT);
        check(menu.tab() == TAB_GRAPHICS, "clicking a tab opens it");
        savePage("tab_graphics");
        const int heading = menu.findRow("Game graphics");
        mouseTo(launcher, window, menu.rowRect(heading - 1), 0.1f, 0);
        pressKey(launcher, SDLK_DOWN);
        check(menu.selectedRow() == heading + 1, "a heading is stepped over");
        clickValue("Anti-aliasing", 0.5f);
        clickValue("Internal resolution", 0.02f);
        clickValue("Detail distance", 0.5f);
        clickValue("Draw distance", 0.02f);
        clickValue("Aspect ratio", 0.5f);
        clickValue("Texture filtering", 0.02f);
        clickValue("Show frame rate", 0.5f);
        check(now.anti_aliasing == 8 && now.internal_resolution == 8 && now.detail_distance == 1 && now.show_frame_rate && now.draw_distance == 2,
              "the graphics choices change");
        check(now.aspect_ratio == 1 && now.texture_filter == 2, "aspect ratio and texture filtering change");
        clickValue("Window mode", 0.5f);
        check(now.fullscreen && menu.row(menu.findRow("Window size")).kind == RowKind::UNUSABLE,
              "fullscreen has no window size");
        pressKey(launcher, SDLK_F11);
        check(!now.fullscreen, "F11 goes back to a window");
        SDL_SetWindowSize(window, 800, 600);
        SDL_SyncWindow(window);
        clickValue("Window size", 0.5f);
        SDL_SyncWindow(window);
        int width = 0;
        int height = 0;
        SDL_GetWindowSize(window, &width, &height);
        check(width == now.window_width && height == now.window_height && width > 800, "the window takes the next size");
        clickValue("Window size", 0.02f);
        clickValue("Window size", 0.5f);
        check(width == now.window_width && height == now.window_height, "smaller, then larger, is the same size again");

        testBugs(launcher, window, savePage);

        mouseTo(launcher, window, menu.tabRect(TAB_AUDIO), 0.5f, SDL_BUTTON_LEFT);
        const SDL_FRect value = menu.valueRect(0);
        const auto volumeAt = [&](int bars) { return (50.0f + bars * 40.0f - 20.0f) / value.w; };
        mouseTo(launcher, window, value, volumeAt(4), SDL_BUTTON_LEFT);
        check(now.volume == 4, "clicking the volume bar sets it");
        mouseTo(launcher, window, value, 0.01f, SDL_BUTTON_LEFT);
        pressKey(launcher, SDLK_LEFT);
        check(now.volume == 0, "volume stops at silent");
        for (int i = 0; i < 7; i++) {
            pressKey(launcher, SDLK_RIGHT, i > 0);
        }
        check(now.volume == 7, "holding right raises the volume");
        clickValue("Speakers", 0.5f);
        check(!now.speakers.empty(), "speakers can be chosen");
        clickValue("Sound in background", 0.5f);
        check(!now.background_sound, "sound in background turns off");
        savePage("tab_audio");

        mouseTo(launcher, window, menu.tabRect(TAB_CONTROLS), 0.5f, SDL_BUTTON_LEFT);
        clickValue("Rumble", 0.5f);
        check(!now.rumble, "clicking Rumble turns it off");
        mouseTo(launcher, window, menu.controlRect(N64_A, KEYS_LEFT), 0.5f, SDL_BUTTON_LEFT);
        check(menu.listening() && menu.selectedRow() == N64_A, "clicking a key waits for a new one");
        savePage("tab_controls");
        pressKey(launcher, SDLK_ESCAPE);
        check(!menu.listening() && menu.isOpen() && now.controls == Controls(), "Escape cancels it");
        pressKey(launcher, SDLK_RETURN);
        pressKey(launcher, SDLK_RETURN, true);
        check(menu.listening(), "still holding Enter isn't the new key");
        pressKey(launcher, SDLK_C);
        const Controls& controls = now.controls;
        check(!menu.listening() && controls.keys[KEYS_LEFT][N64_A] == SDL_SCANCODE_C &&
                  controls.keys[KEYS_LEFT][N64_C_DOWN] == SDL_SCANCODE_SPACE,
              "a key in use trades places");
        pressKey(launcher, SDLK_RETURN);
        pressKey(launcher, SDLK_LEFTBRACKET);
        check(controls.keys[KEYS_LEFT][N64_A] == SDL_SCANCODE_LEFTBRACKET, "a free key is taken");
        mouseTo(launcher, window, menu.controlRect(N64_Z, KEYS_RIGHT), 0.5f, SDL_BUTTON_LEFT);
        pressKey(launcher, SDLK_W);
        check(controls.keys[KEYS_RIGHT][N64_Z] == SDL_SCANCODE_W && controls.keys[KEYS_LEFT][N64_Z] == SDL_SCANCODE_UP,
              "a key of the other player trades places too");
        pressKey(launcher, SDLK_RETURN);
        pressGamepad(launcher, SDL_GAMEPAD_BUTTON_EAST);
        check(!menu.listening() && menu.isOpen(), "a gamepad can leave the key wait");

        mouseTo(launcher, window, menu.controlRect(N64_Z, GAMEPAD), 0.5f, SDL_BUTTON_LEFT);
        pushStick(launcher, 30000, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER);
        check(controls.pad[N64_Z].axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, "a trigger can be chosen");
        pressGamepad(launcher, SDL_GAMEPAD_BUTTON_SOUTH);
        pressGamepad(launcher, SDL_GAMEPAD_BUTTON_EAST);
        check(controls.pad[N64_Z].button == SDL_GAMEPAD_BUTTON_EAST && menu.isOpen(), "gamepad B can be chosen");
        pressGamepad(launcher, SDL_GAMEPAD_BUTTON_SOUTH);
        pushStick(launcher, -30000);
        pushStick(launcher, -31000);
        check(controls.pad[N64_Z] == Controls().pad[N64_STICK_UP] &&
                  controls.pad[N64_STICK_UP].button == SDL_GAMEPAD_BUTTON_EAST && menu.selectedRow() == N64_Z,
              "a stick can be chosen without moving the highlight");
        pushStick(launcher, 0);
        expected = now;
    }
    check(loadSettings(settings) == expected, "every setting is remembered");
    {
        Launcher launcher(window, renderer, settings, art);
        SettingsMenu& menu = launcher.settingsMenu();
        mouseToRow(launcher, window, MAIN_SETTINGS, SDL_BUTTON_LEFT);
        mouseTo(launcher, window, menu.tabRect(TAB_CONTROLS), 0.5f, SDL_BUTTON_LEFT);
        mouseTo(launcher, window, menu.rowRect(menu.findRow("Reset to defaults")), 0.2f, SDL_BUTTON_LEFT);
        check(launcher.settings().controls == Controls(), "Reset to defaults resets the controls");
        mouseTo(launcher, window, menu.tabRect(TAB_GAMEPLAY), 0.5f, SDL_BUTTON_LEFT);
        mouseTo(launcher, window, menu.rowRect(0), 0.2f, SDL_BUTTON_LEFT);
        mouseTo(launcher, window, menu.rowRect(menu.findRow("Quit to desktop")), 0.2f, SDL_BUTTON_LEFT);
        check(launcher.result() == LauncherResult::EXIT, "Quit to desktop leaves");
    }
    {
        Launcher launcher(window, renderer, settings, art);
        check(launcher.racePage().isOpen(), "with the launcher off, the race's page is there right away");
    }
    SDL_RemovePath(settings.c_str());
}

// Saves the real scene at several shapes, and a second of it to see it move.
void testScene(SDL_Window* window, SDL_Renderer* renderer, const std::string& settings, const std::string& folder,
               const std::string& art) {
    Launcher launcher(window, renderer, settings, art);
    check(launcher.message().empty(), "every picture in the art folder loads");
    savePicture(launcher, window, renderer, 1920, 1080, folder + "/scene_16x9.png");
    pressKey(launcher, SDLK_DOWN);
    savePicture(launcher, window, renderer, 1024, 768, folder + "/scene_4x3.png");
    savePicture(launcher, window, renderer, 2560, 1080, folder + "/scene_21x9.png");
    SDL_SetWindowSize(window, 960, 540);
    SDL_SyncWindow(window);
    SDL_PumpEvents();
    SDL_Surface* before = nullptr;
    bool moves = true;
    for (int frame = 0; frame < 8; frame++) {
        launcher.draw(1.0f + frame * 0.1f);
        SDL_Surface* now = SDL_RenderReadPixels(renderer, nullptr);
        SDL_SavePNG(now, (folder + "/scene_move_" + std::to_string(frame) + ".png").c_str());
        moves = moves && (before == nullptr ||
                          SDL_memcmp(before->pixels, now->pixels, size_t(now->pitch) * size_t(now->h)) != 0);
        SDL_DestroySurface(before);
        before = now;
    }
    SDL_DestroySurface(before);
    check(moves, "the scene moves");
}

// ---- Languages ----

struct DrawnText {
    std::string text;
    SDL_FRect place;
};
std::vector<DrawnText> s_drawn;  // since the last look
std::vector<std::string> s_warnings;  // from the log

void onDrawnText(std::string_view text, const SDL_FRect& place) {
    s_drawn.push_back({std::string(text), place});
}

// Every text of English in brackets and with its vowels doubled, about a third longer. So on the
// screen, words without brackets don't come from the language files.
std::string makeTestLanguage(const std::string& english) {
    std::string error;
    const std::optional<Json> json = parseJson(english, error);
    std::string result = "{";
    for (const auto& [key, value] : *json->as<Json::Object>()) {
        std::string text;
        bool in_placeholder = false;
        for (const char letter : *value.as<std::string>()) {
            in_placeholder = letter == '{' || (in_placeholder && letter != '}');
            const bool doubled = !in_placeholder && SDL_strchr("aeiouAEIOU", letter) != nullptr;
            text.append(doubled ? 2 : 1, letter);
        }
        result += (result.size() > 1 ? ",\n\"" : "\n\"") + key + "\": \"[" + text + "]\"";
    }
    return result + "\n}\n";
}

std::string readText(const std::string& path) {
    size_t size = 0;
    char* const bytes = static_cast<char*>(SDL_LoadFile(path.c_str(), &size));
    const std::string text(bytes != nullptr ? bytes : "", size);
    SDL_free(bytes);
    return text;
}

// Names, numbers and signs, which are the same in every language.
bool isLanguageFree(const std::string& text, const std::string& speakers) {
    static const std::set<std::string> SAME = {"Open", "Road", "64", "N64", "Open Road 64", ""};
    if (text.ends_with("...") && speakers.starts_with(text.substr(0, text.size() - 3))) {
        return true;  // the system's own name for them, cut to fit
    }
    const bool only_numbers = text.find_first_not_of("0123456789 x") == std::string::npos;
    const bool function_key = text.size() <= 3 && text[0] == 'F';
    return SAME.contains(text) || text == speakers || text.size() == 1 || only_numbers || function_key;
}

// Draws once and looks at every text: is it translated, and does it fit?
void lookAtTexts(Launcher& launcher, std::set<std::string>& english, std::set<std::string>& too_long) {
    constexpr float SCREEN_WIDTH = 1440.0f;  // on a 4:3 screen, the narrowest
    s_drawn.clear();
    launcher.draw(1.0f);
    bool goes_on = false;  // the next text is another line of the same long one
    const DrawnText* before = nullptr;
    for (const DrawnText& drawn : s_drawn) {
        const SDL_FRect& place = drawn.place;
        const DrawnText* const last = std::exchange(before, &drawn);
        if (last != nullptr && last->text == drawn.text && last->place.x == place.x && last->place.y == place.y) {
            continue;  // first the outline, then the text itself
        }
        if (!goes_on && !drawn.text.starts_with('[') && !isLanguageFree(drawn.text, launcher.settings().speakers)) {
            english.insert(drawn.text);
        }
        if (drawn.text.starts_with('[') || goes_on) {
            goes_on = !drawn.text.ends_with(']');
        }
        if (drawn.text.starts_with('[') && drawn.text.ends_with("...")) {
            too_long.insert("cut off: " + drawn.text);
            goes_on = false;
        }
        if (place.x < 0.0f || place.x + place.w > SCREEN_WIDTH) {
            too_long.insert("off a 4:3 screen: " + drawn.text);
        }
        for (const DrawnText& other : s_drawn) {
            const bool same_line = std::abs(other.place.y - place.y) < place.h;
            if (same_line && other.place.x > place.x && other.place.x < place.x + place.w) {
                too_long.insert("runs into the next text: " + drawn.text);
            }
        }
    }
}

// Goes through every row of every tab with every choice it has.
void lookAtSettings(Launcher& launcher, SDL_Window* window, std::set<std::string>& english,
                    std::set<std::string>& too_long) {
    SettingsMenu& menu = launcher.settingsMenu();
    for (int tab = 0; tab < TAB_COUNT; tab++) {
        mouseTo(launcher, window, menu.tabRect(tab), 0.5f, SDL_BUTTON_LEFT);
        pressKey(launcher, SDLK_UP);
        lookAtTexts(launcher, english, too_long);
        pressKey(launcher, SDLK_DOWN);
        while (menu.selectedRow() >= 0) {
            lookAtTexts(launcher, english, too_long);
            const MenuRow row = menu.row(menu.selectedRow());
            if (row.kind == RowKind::CHOICE && row.label != langText("settings.gameplay.language")) {
                const int choices = tab == TAB_BUGS ? 1 : 12;  // on and off, or up to so many
                for (int i = 0; i < choices; i++) {
                    pressKey(launcher, SDLK_RIGHT);
                    lookAtTexts(launcher, english, too_long);
                }
            } else if (row.kind == RowKind::CONTROL) {
                pressKey(launcher, SDLK_RETURN);
                lookAtTexts(launcher, english, too_long);
                pressKey(launcher, SDLK_ESCAPE);
                pressKey(launcher, SDLK_RIGHT);
                pressKey(launcher, SDLK_RETURN);
                lookAtTexts(launcher, english, too_long);
                pressKey(launcher, SDLK_ESCAPE);
                pressKey(launcher, SDLK_RIGHT);
                lookAtTexts(launcher, english, too_long);
                pressKey(launcher, SDLK_LEFT);
                pressKey(launcher, SDLK_LEFT);
            } else if (row.label == langText("settings.controls.reset")) {
                pressKey(launcher, SDLK_RETURN);
                lookAtTexts(launcher, english, too_long);
            }
            pressKey(launcher, SDLK_DOWN);
        }
    }
}

// The names of the tabs, which are longer in some languages, keep clear of each other.
void checkTabNames(Launcher& launcher) {
    std::vector<SDL_FRect> names;
    s_drawn.clear();
    launcher.draw(1.0f);
    for (const char* const key : {"gameplay", "graphics", "controls", "bugs", "audio", "mods", "about"}) {
        const auto found = std::ranges::find(s_drawn, langText(std::string("settings.tabs.") + key), &DrawnText::text);
        names.push_back(found != s_drawn.end() ? found->place : SDL_FRect{});
    }
    names.push_back(launcher.settingsMenu().closeRect());
    bool apart = names[0].w > 0.0f;
    for (size_t i = 1; i < names.size(); i++) {
        apart = apart && names[i].x - (names[i - 1].x + names[i - 1].w) >= 12.0f;
    }
    check(apart, "the names of the tabs are well apart");
}

// In the corner of the first screen, clear of everything else, and on About.
void testVersion(SDL_Window* window, SDL_Renderer* renderer, const std::string& settings, const std::string& folder) {
    const std::string version = langText("launcher.version", {{"version", OR64_VERSION}});
    SDL_SetWindowSize(window, 1024, 768);
    SDL_SyncWindow(window);
    SDL_PumpEvents();
    Launcher launcher(window, renderer, settings, folder + "/no_art");
    const auto placeOfVersion = [&] {
        s_drawn.clear();
        launcher.draw(1.0f);
        const auto found = std::ranges::find(s_drawn, version, &DrawnText::text);
        return found != s_drawn.end() ? found->place : SDL_FRect{};
    };
    watchDrawnText(onDrawnText);
    const SDL_FRect corner = placeOfVersion();
    check(corner.x > 1000 && corner.x + corner.w < 1440 && corner.y > 1000 && corner.y + corner.h < 1080,
          "the version is in the bottom right corner");
    launcher.showMessage(langText("render.no_vulkan", {{"reason", "VK_ERROR_INCOMPATIBLE_DRIVER"}}));
    placeOfVersion();
    check(std::ranges::none_of(s_drawn, [&](const DrawnText& other) {
              return other.text != version && SDL_HasRectIntersectionFloat(&corner, &other.place);
          }), "a long message doesn't reach it");
    mouseToRow(launcher, window, 2, SDL_BUTTON_LEFT);
    mouseTo(launcher, window, launcher.settingsMenu().tabRect(TAB_ABOUT), 0.5f, SDL_BUTTON_LEFT);
    check(placeOfVersion().w > 0, "About has the version too");
    checkTabNames(launcher);
    watchDrawnText(nullptr);
}

// No text lies on another one, whichever row is chosen and however long its help is.
void testOverlaps(SDL_Window* window, SDL_Renderer* renderer, const std::string& settings, const std::string& folder) {
    std::set<std::string> on_others;
    SDL_SetWindowSize(window, 1024, 768);
    SDL_SyncWindow(window);
    SDL_PumpEvents();
    Launcher launcher(window, renderer, settings, folder + "/no_art");
    const auto look = [&] {
        s_drawn.clear();
        launcher.draw(1.0f);
        for (const DrawnText& a : s_drawn) {
            for (const DrawnText& b : s_drawn) {
                if (a.text != b.text && SDL_HasRectIntersectionFloat(&a.place, &b.place)) {
                    on_others.insert(a.text + " / " + b.text);
                }
            }
        }
    };
    watchDrawnText(onDrawnText);
    SettingsMenu& menu = launcher.settingsMenu();
    mouseToRow(launcher, window, 2, SDL_BUTTON_LEFT);
    check(menu.isOpen(), "the settings open to look for overlapping texts");
    for (int tab = 0; tab < TAB_COUNT; tab++) {
        mouseTo(launcher, window, menu.tabRect(tab), 0.5f, SDL_BUTTON_LEFT);
        pressKey(launcher, SDLK_UP);
        look();
        for (pressKey(launcher, SDLK_DOWN); menu.selectedRow() >= 0; pressKey(launcher, SDLK_DOWN)) {
            look();
        }
    }
    watchDrawnText(nullptr);
    for (const std::string& pair : on_others) {
        std::printf("      on each other: %s\n", pair.c_str());
    }
    check(on_others.empty(), "no text in the settings lies on another");
}

void testLanguages(SDL_Window* window, SDL_Renderer* renderer, const std::string& settings, const std::string& folder) {
    const std::string lang = folder + "/lang";
    const std::string english = readText(std::string(LANG_FOLDER) + "/en.json");
    const std::string test_language = makeTestLanguage(english);
    SDL_CreateDirectory(lang.c_str());
    SDL_SaveFile((lang + "/en.json").c_str(), english.data(), english.size());
    SDL_SaveFile((lang + "/test.json").c_str(), test_language.data(), test_language.size());
    check(loadLanguages(lang).empty() && languages().size() == 2, "a new file in lang/ is a new language");
    SDL_SetWindowSize(window, 1024, 768);
    SDL_SyncWindow(window);
    SDL_PumpEvents();
    {
        Launcher launcher(window, renderer, settings, folder + "/no_art");
        SettingsMenu& menu = launcher.settingsMenu();
        mouseToRow(launcher, window, 2, SDL_BUTTON_LEFT);
        const int row = menu.findRow("Language");
        check(menu.row(row).kind == RowKind::CHOICE && menu.row(row).value == "English", "now there is a choice");
        mouseTo(launcher, window, menu.valueRect(row), 0.5f, SDL_BUTTON_LEFT);
        check(currentLanguage() == "test" && menu.row(row).label == "[Laanguuaagee]", "it changes the words at once");
        check(loadSettings(settings).language == "test", "it is saved by its code");
        mouseTo(launcher, window, menu.valueRect(row), 0.02f, SDL_BUTTON_LEFT);
        check(currentLanguage() == "en" && menu.findRow("Language") == row, "and back to English");
        pressKey(launcher, SDLK_LEFT);
        check(currentLanguage() == "test", "keys change it too");
    }
    chooseLanguage("en");
    {
        Launcher launcher(window, renderer, settings, folder + "/no_art");
        check(currentLanguage() == "test", "the language is remembered");
        std::set<std::string> untranslated;
        std::set<std::string> too_long;
        watchDrawnText(onDrawnText);
        for (int row = 0; row < 5; row++) {
            lookAtTexts(launcher, untranslated, too_long);
            pressKey(launcher, SDLK_DOWN);
        }
        mouseToRow(launcher, window, 0, SDL_BUTTON_LEFT);
        lookAtTexts(launcher, untranslated, too_long);  // no ROM here, so it says so
        dropFile(launcher, settings + ".missing");
        lookAtTexts(launcher, untranslated, too_long);
        dropFile(launcher, settings);
        lookAtTexts(launcher, untranslated, too_long);
        savePicture(launcher, window, renderer, 1024, 768, folder + "/language_menu.png");
        mouseToRow(launcher, window, 2, SDL_BUTTON_LEFT);
        checkTabNames(launcher);
        lookAtSettings(launcher, window, untranslated, too_long);
        for (int tab = 0; tab < TAB_COUNT; tab++) {
            mouseTo(launcher, window, launcher.settingsMenu().tabRect(tab), 0.5f, SDL_BUTTON_LEFT);
            savePicture(launcher, window, renderer, 1024, 768, folder + "/language_tab_" + std::to_string(tab) + ".png");
        }
        watchDrawnText(nullptr);
        for (const std::string& text : untranslated) {
            std::printf("      still English: %s\n", text.c_str());
        }
        check(untranslated.empty(), "nothing in the launcher and settings is still English");
        for (const std::string& text : too_long) {
            std::printf("      %s\n", text.c_str());  // the layout is made for English, so only told
        }
    }
#if OR64_CRASH_HANDLER
    {
        const CrashMessage& message = crashMessage(L"built-in", L"built-in\n\nC:\\crashes\\one");
        const std::wstring text = message.text;
        check(message.title[0] == L'[' && text[0] == L'[' && text.ends_with(L"]\n\nC:\\crashes\\one"),
              "the crash message is in the player's language, with its folder");
    }
#endif
    SDL_SaveFile(settings.c_str(), "language=gone\n", 14);
    {
        Launcher launcher(window, renderer, settings, folder + "/no_art");
        check(currentLanguage() == "en" && launcher.settings().language == "gone",
              "a language that is gone is shown in English");
    }
    SDL_RemovePath(settings.c_str());

    s_warnings.clear();
    const std::string broken = "{\n  \"language.name\": \"Broken\",\n  \"launcher.start\": 5\n}";
    SDL_SaveFile((lang + "/test.json").c_str(), broken.data(), broken.size());
    check(loadLanguages(lang) == "Couldn't read lang/test.json. The log says why." && languages().size() == 1 &&
              langText("launcher.start") == "Start game",
          "a broken file is left out and told to the player");
    for (const std::string& line : s_warnings) {
        std::printf("      %s\n", line.c_str());
    }
    check(s_warnings.size() == 1 && s_warnings[0].starts_with("lang/test.json: line 3: "),
          "the log has the file, line and reason");
    SDL_RemovePath((lang + "/test.json").c_str());
    SDL_RemovePath((lang + "/en.json").c_str());
    check(loadLanguages(lang) == "Couldn't read lang/en.json. The log says why.",
          "without any language it still says so");
    {
        Launcher launcher(window, renderer, settings, folder + "/no_art");
        savePicture(launcher, window, renderer, 1024, 768, folder + "/no_language.png");
    }
    SDL_RemovePath(settings.c_str());
    SDL_RemovePath(lang.c_str());
    loadLanguages(LANG_FOLDER);
}

void testUnsavedSettings(SDL_Window* window, SDL_Renderer* renderer, const std::string& folder) {
    Launcher launcher(window, renderer, folder + "/nowhere/settings.txt", folder + "/no_art");
    s_warnings.clear();
    s_drawn.clear();
    mouseToRow(launcher, window, 2, SDL_BUTTON_LEFT);
    pressKey(launcher, SDLK_RETURN);
    watchDrawnText(onDrawnText);
    launcher.draw(1.0f);
    watchDrawnText(nullptr);
    const bool told = std::any_of(s_drawn.begin(), s_drawn.end(), [](const DrawnText& drawn) {
        return drawn.text == langText("settings.not_saved");
    });
    check(told && s_warnings.size() == 1, "settings that can't be saved are told and logged");
    for (const std::string& line : s_warnings) {
        std::printf("      %s\n", line.c_str());
        check(line.find("nowhere") == std::string::npos, "without the folder, which can hold the player's name");
    }
}

void testLettering() {
    const TextStyle style = {27.0f, 4.4f};
    check(canDrawText("Az 09") && !canDrawText("\u00E4"), "it knows which letters it has");
    check(textWidth("\u00E4", style) == textWidth("\u4E2D", style) && textWidth("\u00E4", style) > textWidth(" ", style),
          "a missing letter is one stand-in, however many bytes it has");
    check(textWidth("\xC3", style) > 0.0f && textWidth("a\u00A0b", style) == textWidth("a b", style),
          "broken UTF-8 and the no-break space are fine");
    bool same = true;
    for (int i = 0; i < SDL_SCANCODE_COUNT; i++) {
        const auto key = static_cast<SDL_Scancode>(i);
        const std::string name = SDL_GetKeyName(SDL_GetKeyFromScancode(key, SDL_KMOD_NONE, false));
        const std::string expected = !name.empty() && canDrawText(name) ? name : SDL_GetScancodeName(key);
        // Without a real screen, SDL doesn't use Windows' names for these.
        const bool windows_name = expected == "Application" || expected == "Left GUI" || expected == "Right GUI";
        if (keyLabel(key) != expected && !windows_name) {
            std::printf("      %s is now %s\n", expected.c_str(), keyLabel(key).c_str());
            same = false;
        }
    }
    check(same, "in English every key has the name it always had");
}

void run(SDL_Window* window, SDL_Renderer* renderer, const std::string& rom, const std::string& folder,
         const char* art) {
    const std::string settings = folder + "/settings.txt";
    SDL_RemovePath(settings.c_str());
#if OR64_DEV_TOOLS
    enum { START, ROM, SETTINGS, VIEWER, EXIT };
#else
    enum { START, ROM, SETTINGS, EXIT };
#endif
    {
        Launcher launcher(window, renderer, settings, folder + "/no_art");
        check(launcher.romStatus() == RomStatus::MISSING && launcher.selectedRow() == ROM, "first run asks for the ROM");
        savePicture(launcher, window, renderer, 1280, 720, folder + "/first_run.png");

        mouseToRow(launcher, window, START, SDL_BUTTON_LEFT);
        check(launcher.result() == LauncherResult::OPEN && !launcher.message().empty(), "can't start without a ROM");
        mouseToRow(launcher, window, START, SDL_BUTTON_RIGHT);
        check(launcher.message().empty(), "right click clears the message");
#if OR64_DEV_TOOLS
        mouseToRow(launcher, window, VIEWER, SDL_BUTTON_LEFT);
        check(launcher.result() == LauncherResult::OPEN && !launcher.message().empty(), "nor open the viewer");
#endif

        dropFile(launcher, settings + ".missing");
        check(launcher.romStatus() == RomStatus::MISSING && !launcher.message().empty(), "missing file is refused");

        size_t size = 0;
        auto* bytes = static_cast<Uint8*>(SDL_LoadFile(rom.c_str(), &size));
        if (bytes != nullptr) {
            bytes[size / 2] ^= 1;
            SDL_SaveFile((folder + "/changed.z64").c_str(), bytes, size);
            SDL_free(bytes);
        }
        dropFile(launcher, folder + "/changed.z64");
        check(launcher.romStatus() != RomStatus::READY, "ROM with one changed bit is refused");
        savePicture(launcher, window, renderer, 1280, 720, folder + "/wrong_rom.png");
        SDL_RemovePath((folder + "/changed.z64").c_str());

        writeSwapped(rom, folder + "/swapped.v64", 2);
        writeSwapped(rom, folder + "/swapped.n64", 4);
        check(checkRom(folder + "/swapped.v64") == RomStatus::READY, ".v64 byte order is accepted");
        check(checkRom(folder + "/swapped.n64") == RomStatus::READY, ".n64 byte order is accepted");
        SDL_RemovePath((folder + "/swapped.v64").c_str());
        SDL_RemovePath((folder + "/swapped.n64").c_str());

        dropFile(launcher, rom);
        check(launcher.romStatus() == RomStatus::READY && launcher.selectedRow() == START, "the right ROM is accepted");
    }
    {
        Launcher launcher(window, renderer, settings, folder + "/no_art");
        check(launcher.romStatus() == RomStatus::READY, "the ROM is remembered");
        savePicture(launcher, window, renderer, 1920, 1080, folder + "/wide_16x9.png");
        savePicture(launcher, window, renderer, 1024, 768, folder + "/old_4x3.png");
        savePicture(launcher, window, renderer, 2560, 1080, folder + "/ultrawide_21x9.png");

        pressKey(launcher, SDLK_UP);
        check(launcher.selectedRow() == EXIT, "up from the top row wraps to the bottom");
        pressKey(launcher, SDLK_DOWN);
        pressGamepad(launcher, SDL_GAMEPAD_BUTTON_DPAD_DOWN);
        check(launcher.selectedRow() == ROM, "keys and gamepad move the same highlight");
        pushStick(launcher, 30000);
        pushStick(launcher, 32000);
        check(launcher.selectedRow() == SETTINGS, "holding the stick moves one row");
        pushStick(launcher, 0);
        pushStick(launcher, -30000);
        check(launcher.selectedRow() == ROM, "the stick moves back up");
        mouseToRow(launcher, window, SETTINGS, 0);
        check(launcher.selectedRow() == SETTINGS, "pointing at a row selects it");
        mouseToRow(launcher, window, START, SDL_BUTTON_LEFT);
        check(launcher.racePage().isOpen(), "clicking Start game opens the race's page");
        testRacePage(launcher, window, renderer, folder);
        testOnlinePage(launcher, window, renderer, folder);
        testTwoPrograms(folder);
#if OR64_DEV_TOOLS
        mouseToRow(launcher, window, VIEWER, SDL_BUTTON_LEFT);
        check(launcher.result() == LauncherResult::OPEN_VIEWER, "clicking Viewer opens it");
        launcher.reopen();
        launcher.showMessage(langText("render.no_vulkan", {{"reason", "VK_ERROR_INCOMPATIBLE_DRIVER"}}));
        savePicture(launcher, window, renderer, 1024, 768, folder + "/long_message_4x3.png");
#endif
        mouseToRow(launcher, window, EXIT, 0);
        pressGamepad(launcher, SDL_GAMEPAD_BUTTON_SOUTH);
        check(launcher.result() == LauncherResult::EXIT, "gamepad A on Exit leaves");
    }
    testSettings(window, renderer, settings, folder, art != nullptr ? art : folder + "/no_art");
    testOwnArt(window, renderer, settings, folder);
    testLettering();
    testUnsavedSettings(window, renderer, folder);
    testVersion(window, renderer, settings, folder);
    testOverlaps(window, renderer, settings, folder);
    testLanguages(window, renderer, settings, folder);
    if (art != nullptr) {
        testScene(window, renderer, settings, folder, art);
    }
    SDL_RemovePath(settings.c_str());
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 3 && argc != 4) {
        std::printf("usage: launcher_test <your ROM> <empty folder> [art folder]\n");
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
        }
    });
    check(loadLanguages(LANG_FOLDER).empty(), "the shipped languages load");
    run(window, renderer, argv[1], argv[2], argc == 4 ? argv[3] : nullptr);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    std::printf("%d failed\n", s_failures);
    return s_failures == 0 ? 0 : 1;
}
