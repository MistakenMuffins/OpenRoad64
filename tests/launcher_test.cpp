// Runs the launcher without a visible window: sends it input, checks what it
// does, and saves pictures of it at several window shapes.
//
//   launcher_test <your ROM> <empty folder for pictures and test files> [art folder]

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "core/json.hpp"
#include "core/lang.hpp"
#include "debug/log.hpp"
#include "discord/discord.hpp"
#include "highlights.hpp"
#include "launcher/launcher.hpp"
#include "menu/input_labels.hpp"
#include "program/crash_message.hpp"
#include "program/languages.hpp"
#include "game/race/rules.hpp"
#include "updates/updates.hpp"

namespace {

int s_failures = 0;
std::vector<std::string> s_warnings;  // from the log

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
    event.gbutton.which = 1;
    launcher.handleEvent(event);
}

void pushStick(Launcher& launcher, Sint16 value, SDL_GamepadAxis axis = SDL_GAMEPAD_AXIS_LEFTY) {
    SDL_Event event = {};
    event.type = SDL_EVENT_GAMEPAD_AXIS_MOTION;
    event.gaxis.axis = static_cast<Uint8>(axis);
    event.gaxis.value = value;
    event.gaxis.which = 1;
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

// Start opens the main menu. This goes on to the page with all of a race's settings.
void openAllSettings(Launcher& launcher, SDL_Window* window) {
    mouseToRow(launcher, window, 0, SDL_BUTTON_LEFT);
    launcher.ui().scripts().open("base:main");  // past the title
    launcher.ui().scripts().open("base:race");
}

// With the keys, so that rows that are out of sight get into it.
void clickRow(Launcher& launcher, SDL_Window* window, const char* key, float across) {
    RacePage& page = launcher.racePage();
    const int row = findRow(page.rows(), langText(key));
    for (int i = 0; i < 100 && page.selectedRow() != row; i++) {
        pressKey(launcher, SDLK_DOWN);
    }
    mouseTo(launcher, window, page.valueRect(row), across, SDL_BUTTON_LEFT);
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

// A click on that choice of a row in the settings: the button with its name, or an arrow ("<" or ">").
void clickChoice(Launcher& launcher, SDL_Window* window, const std::string& label, const std::string& choice) {
    SettingsMenu& menu = launcher.settingsMenu();
    const int index = menu.findRow(label);
    if (index < 0) {
        check(false, (label + " is a row").c_str());
        return;
    }
    menu.scrollTo(index);
    const MenuRow row = menu.row(index);
    const std::vector<SDL_FRect> buttons = menu.choiceRectsOf(row, index);
    const bool is_arrow = choice == "<" || choice == ">";
    const auto number = is_arrow ? (choice == ">" ? 1 : 0) : std::ranges::find(row.choices, choice) - row.choices.begin();
    const bool is_there = is_arrow ? buttons.size() == 2 && row.choices.size() != 2 : number < static_cast<long>(row.choices.size()) && buttons.size() == row.choices.size();
    if (!is_there) {
        check(false, (label + " can be clicked at " + choice).c_str());
        return;
    }
    mouseTo(launcher, window, buttons[static_cast<size_t>(number)], 0.5f, SDL_BUTTON_LEFT);
}

struct ShownText {
    std::string text;
    SDL_FRect place;
};
std::vector<ShownText> s_drawn;  // since the last look

void onDrawnText(std::string_view text, const SDL_FRect& place) {
    s_drawn.push_back({std::string(text), place});
}

// The tab with a switch for each of the original's bugs.
void testBugs(Launcher& launcher, SDL_Window* window, const std::function<void(const std::string&)>& savePage) {
    SettingsMenu& menu = launcher.settingsMenu();
    const OriginalBugs& bugs = launcher.settings().bugs;
    // On its name: then the next choice comes.
    const auto click = [&](const std::string& label) {
        menu.scrollTo(menu.findRow(label));
        mouseTo(launcher, window, menu.rowRect(menu.findRow(label)), 0.1f, SDL_BUTTON_LEFT);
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
    clickChoice(launcher, window, "Sinking tail", "Off");
    clickChoice(launcher, window, "Sinking tail", "Off");
    check(!bugs.has(OriginalBug::REAR_GROUND_TEST), "a click on Off turns it off, and once more changes nothing");
    clickChoice(launcher, window, "Sinking tail", "On");
    check(bugs == OriginalBugs::defaults(), "and one on On turns it on");
    savePage("tab_bugs_end");

    click("All fixed");
    check(count() == 0, "All fixed turns every bug off");
    click("All like the original");
    check(count() == static_cast<long>(std::size(ORIGINAL_BUGS)), "All like the original turns every bug on");

    for (int i = 0; i < 30; i++) {
        turnWheel(launcher, -1);
    }
    const SDL_FRect last = menu.rowRect(menu.findRow(langText("bugs.rider_shadow_not_turned")));
    check(last.y > 50 && last.y + last.h < 960, "the wheel scrolls to the end");
    mouseTo(launcher, window, menu.scrollBarRect(), 0.5f, SDL_BUTTON_LEFT);
    SDL_Event drag = {};
    drag.type = SDL_EVENT_MOUSE_MOTION;
    drag.motion.state = SDL_BUTTON_LMASK;
    launcher.handleEvent(drag);
    check(menu.rowRect(0).y > 50, "the scroll bar can be dragged back to the start");
    for (int i = 0; i < 60 && menu.selectedRow() != menu.findRow("Frozen police lights"); i++) {
        pressKey(launcher, SDLK_DOWN);
    }
    const SDL_FRect selected = menu.rowRect(menu.selectedRow());
    check(selected.y > 50 && selected.y + selected.h < 960, "the selected bug is always in sight");
    pressKey(launcher, SDLK_LEFT);
    check(!bugs.has(OriginalBug::POLICE_LIGHTS_FROZEN), "keys change a bug");
}

// Its rows by mouse, keys and gamepad.
void testRacePage(Launcher& launcher, SDL_Window* window, SDL_Renderer* renderer, const std::string& folder) {
    RacePage& page = launcher.racePage();
    const RaceChoices& choices = launcher.raceChoices();
    const auto rowOf = [&](const char* key) { return findRow(page.rows(), langText(key)); };
    const auto click = [&](const char* key, float across) { clickRow(launcher, window, key, across); };
    const auto selectRow = [&](const char* key) {
        for (int i = 0; i < 100 && page.selectedRow() != rowOf(key); i++) {
            pressKey(launcher, SDLK_DOWN);
        }
    };
    launcher.ui().scripts().open("base:race");
    const auto savePage = [&](const std::string& name) {
        for (const SDL_Point size : {SDL_Point{1280, 720}, SDL_Point{1024, 768}, SDL_Point{1920, 1080}, SDL_Point{3840, 2160}}) {
            savePicture(launcher, window, renderer, size.x, size.y, folder + "/" + name + "_" + std::to_string(size.x) + ".png");
        }
        SDL_SetWindowSize(window, 1280, 720);
        SDL_SyncWindow(window);
    };
    check(choices.track.text() == "base:track_milk_run" && choices.player_count == 1, "it begins with the first track, alone");
    click("race.mode", 0.5f);
    check(choices.mode == GameMode::PED_HUNT && rulesOf(choices).people_per_km == 6 && rulesOf(choices).vehicles_per_km == 0, "a road has a ped hunt, with its own crowd and no traffic");
    savePage("race_page_ped_hunt");
    click("race.track", 0.5f);
    check(choices.mode == GameMode::PED_HUNT && !isCircuit(choices.mode), "which stays on the next road");
    click("race.track", 0.01f);
    const TextId usual_bike = choices.players[0].bike;
    click("race.mode", 0.5f);
    check(choices.mode == GameMode::COP && raceLevel(choices) == RaceLevel::COP && choices.players[0].bike.text() == "base:bike_police_sport", "a road has Cop mode, on the police's sports bike");
    savePage("race_page_cop_mode");
    click("race.track", 0.5f);
    check(choices.mode == GameMode::COP, "which stays on the next road too");
    click("race.track", 0.01f);
    click("race.mode", 0.5f);
    check(choices.mode == GameMode::FREE_ROAM && choices.players[0].bike == usual_bike, "a free roam, on their own bikes");
    click("race.mode", 0.5f);
    check(choices.mode == GameMode::THRASH && choices.players[0].bike == usual_bike, "but no laps, and everybody has their own bike again");
    std::set<int> police;
    for (int i = 0; i < 9; i++) {
        police.insert(choices.police ? choices.police->most_riders : -1);
        click("race.police", 0.5f);
    }
    check(police.size() == 9 && *police.rbegin() == 30 && !choices.police, "automatic, none, and up to 30 police at once");
    savePage("race_page");

    std::set<std::string> tracks;
    std::set<std::string> untranslated;
    const std::vector<std::string> CIRCUITS = {"base:track_double_eight", "base:track_pit_of_despair", "base:track_sewers", "base:track_figure_eight", "base:track_gravel_pit"};
    int circuits = 0;
    do {
        tracks.insert(choices.track.text());
        const MenuRow row = page.rows()[rowOf("race.track")];
        if (row.value.starts_with("track.")) {
            untranslated.insert(row.value);
        }
        if (std::ranges::count(CIRCUITS, choices.track.text()) == 1) {
            circuits++;
            check(isCircuit(choices.mode), "a circuit has laps");
        } else if (choices.mode != GameMode::THRASH) {
            check(false, "a road goes to the finish");
        }
        click("race.track", 0.5f);
    } while (choices.track.text() != "base:track_milk_run" && tracks.size() < 100);
    check(tracks.size() == 58 && circuits == 5 && untranslated.empty(), "all 58 tracks, 5 of them circuits, all with a name");
    click("race.track", 0.01f);
    check(choices.track.text() == "base:track_terminal_ride", "the left arrow goes back, round to the last");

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
    check(choices.computer_riders == ComputerRiders{10, 0.5f}, "ten average riders of the computer at first");
    std::set<int> counts;
    std::set<float> skills;
    for (int i = 0; i < 14; i++) {
        counts.insert(choices.computer_riders.count);
        click("race.computer_riders", 0.5f);
    }
    for (int i = 0; i < 5; i++) {
        skills.insert(choices.computer_riders.skill);
        click("race.skill", 0.5f);
    }
    check(counts.size() == 14 && *counts.begin() == 0 && *counts.rbegin() == 200 && skills == std::set<float>{0, 0.25f, 0.5f, 0.75f, 1}, "from none to 200, and from easiest to toughest");
    check(choices.computer_riders == ComputerRiders{10, 0.5f}, "and round to where it was");
    std::set<std::string> traffic;
    check(!choices.vehicles_per_km && rulesOf(choices).vehicles_per_km == 1.5f, "few vehicles at first, as on the N64");
    for (int i = 0; i < 5; i++) {
        traffic.insert(page.rows()[rowOf("race.traffic")].value);
        click("race.traffic", 0.5f);
    }
    check(traffic.size() == 5 && !choices.vehicles_per_km, "as on the N64 and four amounts of traffic to choose from");
    std::set<std::string> people;
    std::set<float> amounts;
    check(!choices.people_per_km && rulesOf(choices).people_per_km == 1, "few people at first, as on the N64");
    for (int i = 0; i < 8; i++) {
        people.insert(page.rows()[rowOf("race.people")].value);
        amounts.insert(rulesOf(choices).people_per_km);
        click("race.people", 0.5f);
    }
    check(people.size() == 8 && amounts == std::set<float>{0, 1, 2.5f, 3, 6, 12, 25} && !choices.people_per_km, "as on the N64, its four amounts of people and three more to choose from");
    savePage("race_page_riders");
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
    selectRow("race.device");

    pressGamepad(launcher, SDL_GAMEPAD_BUTTON_DPAD_UP);
    check(page.selectedRow() == rowOf("race.players"), "the gamepad moves too");
    pressGamepad(launcher, SDL_GAMEPAD_BUTTON_DPAD_RIGHT);
    pressGamepad(launcher, SDL_GAMEPAD_BUTTON_DPAD_RIGHT);
    check(choices.player_count == 3 && page.selectedRow() == rowOf("race.players"), "three players, and the row stays selected");
    click("race.screen", 0.3f);
    check(choices.has_own_windows, "a window for each");
    click("race.player_shown", 0.3f);
    click("race.device", 0.01f);
    check(choices.players[1].device == DEVICE_COUNT - 1 && choices.players[0].device != DEVICE_COUNT - 1, "each player has choices of his own");
    savePage("race_page_players");
    click("race.device", 0.3f);
    pressKey(launcher, SDLK_ESCAPE);
    check(page.openId() == "base:main", "Escape goes back to the main menu");
    pressKey(launcher, SDLK_ESCAPE);
    check(!page.isOpen(), "and once more to the first screen");
    openAllSettings(launcher, window);
    check(choices.player_count == 3, "the choices are still there");
    click("race.start", 0.2f);
    check(launcher.result() == LauncherResult::START_GAME, "Ride starts the race");
    launcher.reopen();
    pressKey(launcher, SDLK_ESCAPE);
    pressKey(launcher, SDLK_ESCAPE);
    check(!page.isOpen() && launcher.result() == LauncherResult::OPEN, "Escape goes back to the first screen");
}

// Two windows of the program host and join on this PC, for real but for the race itself.
void testOnlinePage(Launcher& launcher, SDL_Window* window, SDL_Renderer* renderer, const std::string& folder) {
    RacePage& page = launcher.racePage();
    const auto rowOf = [&](RacePage& of, const char* key) { return findRow(of.rows(), langText(key)); };
    const auto click = [&](const char* key, float across) {
        const int row = rowOf(page, key);
        for (int i = 0; i < 100 && page.selectedRow() != row; i++) {
            pressKey(launcher, SDLK_DOWN);  // there are more rows than fit: this scrolls to it
        }
        mouseTo(launcher, window, page.valueRect(row), across, SDL_BUTTON_LEFT);
    };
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
    // His name, in the settings.
    SettingsMenu& menu = launcher.settingsMenu();
    launcher.raceChoices().player_count = 1;
    menu.open(0);
    mouseTo(launcher, window, menu.tabRect(TAB_ONLINE), 0.5f, SDL_BUTTON_LEFT);
    draw("tab_online");
    check(!SDL_TextInputActive(window), "nobody types yet");
    const auto clickSetting = [&](const char* key) { mouseTo(launcher, window, menu.rowRect(menu.findRow(langText(key))), 0.3f, SDL_BUTTON_LEFT); };
    clickSetting("race.name");
    check(SDL_TextInputActive(window), "one types when a text's row is chosen");
    pressKey(launcher, SDLK_Q);  // else the section before this one
    type("q");
    type("Ann\xC3\xA9");
    draw("tab_online_typing");
    pressKey(launcher, SDLK_BACKSPACE);
    check(launcher.raceChoices().players[0].name == "qAnn" && launcher.settings().player_names[0] == "qAnn" && menu.tab() == TAB_ONLINE, "a name is typed, and Backspace takes a whole letter");
    for (int i = 0; i < 6; i++) {
        pressKey(launcher, SDLK_BACKSPACE);
    }
    type("Annabel");
    clickSetting("race.port");
    check(launcher.raceChoices().players[0].name == "Annabel" && SDL_TextInputActive(window), "a click on another text goes on there");
    for (int i = 0; i < 6; i++) {
        pressKey(launcher, SDLK_BACKSPACE);
    }
    SDL_SetClipboardText("port 18764");
    SDL_Event paste = {};
    paste.type = SDL_EVENT_KEY_DOWN;
    paste.key.key = SDLK_V;
    paste.key.mod = SDL_KMOD_LCTRL;
    launcher.handleEvent(paste);
    check(launcher.settings().host_port == 18764, "Ctrl+V takes the clipboard, and a port only has digits");
    pressKey(launcher, SDLK_ESCAPE);
    check(!SDL_TextInputActive(window) && menu.isOpen(), "Escape leaves the text");
    menu.close();
    launcher.settings().host_for_network = false;  // or Windows' firewall would ask

    openAllSettings(launcher, window);
    launcher.ui().scripts().open("base:multiplayer");
    check(page.isOpen() && page.online() == nullptr && rowOf(page, "multiplayer.host") < 0, "at first everybody plays on this PC, without a network");
    click("race.play", 0.5f);
    click("multiplayer.host", 0.1f);
    check(page.online() != nullptr && page.online()->isHost() && page.openId() == "base:hosting", "the game is open");

    // The other window.
    Settings other_settings;
    other_settings.player_names[0] = "Bob";
    other_settings.host_port = 18764;  // where he looks, too
    other_settings.host_for_network = false;
    WindowPlace place(window, renderer);
    GameUi other_ui(other_settings);
    RaceChoices other_choices;
    MenuArt other_art(folder + "/no_art", other_settings);
    other_art.useRenderer(renderer);
    RacePage other(place, other_ui, other_art, other_settings, folder + "/other_settings.txt", other_choices);
    other.open(launcher.settings().rom_path);
    other_ui.scripts().open("base:main");
    other_ui.scripts().open("base:join");
    const auto wait = [&](const auto& is_done) {
        for (int i = 0; i < 800 && !is_done(); i++) {
            page.update(SDL_GetTicksNS());
            other.update(SDL_GetTicksNS());
            SDL_Delay(5);
        }
        return is_done();
    };
    const auto change = [](RacePage& of, const char* key, int direction) {
        const std::vector<MenuRow> rows = of.rows();
        const int row = findRow(rows, langText(key));
        if (row >= 0) {
            rows[row].change(direction);
        } else {
            check(false, (std::string("there is a row ") + key).c_str());
        }
    };
    const auto rowWith = [](RacePage& of, const std::string& label) { return findRow(of.rows(), label); };
    const auto joinFound = [&] {
        const bool is_found = wait([&] { return rowWith(other, "Annabel") >= 0; });
        if (is_found) {
            other.rows()[static_cast<std::size_t>(rowWith(other, "Annabel"))].change(1);
        }
        return is_found;
    };
    check(joinFound() && other_settings.join_address == Settings().join_address, "the other finds the game by itself, and joins with a click");
    check(wait([&] { return page.online()->client().players().size() == 2 && other.online() != nullptr && other.online()->client().players().size() == 2; }),
          "both see each other's names");
    draw("online_waiting");
    OnlineGame& game = *page.online();
    check(rowOf(page, "multiplayer.start_now") >= 0 && rowOf(page, "race.stop_hosting") >= 0 && other.openId() == "base:watch" && rowOf(other, "multiplayer.exit") >= 0,
          "the host can start, the other only leave");
    check(page.rows()[rowWith(page, "Bob")].kind == RowKind::ACTION && page.rows()[rowWith(page, "Annabel")].kind == RowKind::INFO, "the host can choose the others");
    check(other.online()->say("Hello!") && !game.say(" ") && wait([&] { return game.lobby().chat.size() == 1; }) && game.lobby().chat[0].name == "Bob", "one can write to the others");
    click("race.lobby.chat", 0.2f);
    check(page.openId() == "base:talk" && std::ranges::any_of(page.rows(), [](const MenuRow& row) { return row.value == "Hello!"; }), "and see it on the chat's page");
    draw("online_chat");
    pressKey(launcher, SDLK_ESCAPE);

    click("multiplayer.start_now", 0.1f);
    click("multiplayer.go_on", 0.1f);
    check(page.openId() == "base:thrash", "the host chooses the race as always");
    click("thrash.race", 0.5f);
    const TextId track = launcher.raceChoices().track;
    check(wait([&] { return other.online()->client().world().track == track; }), "the other sees the track");
    const std::vector<MenuRow> watched = other.rows();
    check(std::ranges::all_of(watched, [](const MenuRow& row) { return row.kind != RowKind::CHOICE; }) && watched[findRow(watched, langText("thrash.race"))].value == page.rows()[rowOf(page, "thrash.race")].value,
          "and the same settings, and can't change them");
    const auto drawOther = [&](const std::string& name) {
        other.rows();
        std::swap(launcher.ui().scripts().openMenus(), other_ui.scripts().openMenus());
        draw(name);
        std::swap(launcher.ui().scripts().openMenus(), other_ui.scripts().openMenus());
    };
    drawOther("online_watch");

    click("thrash.go", 0.1f);
    check(wait([&] { return page.openId() == "base:pick" && other.openId() == "base:pick"; }), "then both pick a bike");
    check(other_choices.track == track && other_choices.mode == launcher.raceChoices().mode && raceLevel(other_choices) == raceLevel(launcher.raceChoices()), "for the same race");
    draw("online_pick");
    change(other, "race.ready", 1);
    check(wait([&] { return std::ranges::count(game.lobby().players, true, &LobbyPlayer::is_ready) == 1; }) && !game.wantsRace(), "the race waits for the host");
    check(other.openId() == "base:waiting" && page.openId() == "base:pick", "who is ready waits, and keeps his bike");
    click("race.ready", 0.1f);
    bool host_starts = false, other_starts = false;
    check(wait([&] {
              host_starts |= page.takeStart();
              other_starts |= other.takeStart();
              return host_starts && other_starts;
          }),
          "once both are ready, the race starts");
    check(page.online()->client().localRiders()[0] != other.online()->client().localRiders()[0], "each with a rider of his own");
    page.raceLeft(nullptr);
    check(wait([&] { return !other.online()->client().world().is_running && other.openId() == "base:watch"; }) && other.online()->isConnected() && page.openId() == "base:thrash",
          "the host ends the race, and all are still together");
    page.takeStart();
    other.takeStart();
    other.online()->kick(other.online()->lobby().players[0].number);
    game.kick(game.lobby().players[0].number);
    check(!wait([&] { return game.lobby().players.size() < 2; }), "nobody can remove the host");
    pressKey(launcher, SDLK_ESCAPE);
    pressKey(launcher, SDLK_ESCAPE);
    check(page.openId() == "base:hosting", "Escape goes back to the players");
    const auto clickBob = [&] {
        for (int i = 0; i < 100 && page.selectedRow() != rowWith(page, "Bob"); i++) {
            pressKey(launcher, SDLK_DOWN);  // until he is in sight
        }
        mouseTo(launcher, window, page.rowRect(rowWith(page, "Bob")), 0.2f, SDL_BUTTON_LEFT);
    };
    clickBob();
    check(rowOf(page, "race.lobby.remove.yes") >= 0 && page.selectedRow() == rowOf(page, "race.lobby.remove.no"), "the page asks before it removes somebody");
    draw("online_remove");
    pressKey(launcher, SDLK_RETURN);
    check(rowWith(page, "Bob") >= 0 && game.lobby().players.size() == 2, "No keeps him");
    clickBob();
    click("race.lobby.remove.yes", 0.1f);
    check(wait([&] { return other.online() == nullptr && page.online()->lobby().players.size() == 1; }) && other.isOpen(), "the host removes the other");
    check(other.openId() == "base:join" && !joinFound(), "who doesn't see the game any more");
    other_ui.scripts().open("base:main");
    other_settings.join_address = "127.0.0.1:18764";
    other_ui.scripts().open("base:join");
    change(other, "multiplayer.join_address", 1);
    check(wait([&] { return other.online() == nullptr; }), "and can't come back");
    pressKey(launcher, SDLK_ESCAPE);
    pressKey(launcher, SDLK_ESCAPE);
    check(wait([&] { return page.online() == nullptr && page.openId() == "base:multiplayer"; }), "Escape on that row ends it, and one is back where it began");
    click("multiplayer.join", 0.1f);
    draw("online_join");
    click("multiplayer.refresh", 0.1f);
    check(page.openId() == "base:join" && rowOf(page, "multiplayer.nobody_yet") >= 0, "one can look again");
    click("race.address", 0.3f);
    type("nowhere");
    click("multiplayer.join_address", 0.1f);
    check(page.online() == nullptr, "a wrong address is told at once");
    draw("online_wrong_address");
    pressKey(launcher, SDLK_ESCAPE);
    check(page.openId() == "base:multiplayer" && !SDL_TextInputActive(window), "Escape closes the page");
    click("race.play", 0.5f);
    for (int i = 0; i < 4 && page.isOpen(); i++) {
        pressKey(launcher, SDLK_ESCAPE);
    }
}

// Every function that the program gives to scripts is in the guide. Is it also there for them? The guide's table says so.
void testGuide(Launcher& launcher) {
    std::ifstream file(OR64_MODDING_GUIDE);
    const std::string guide(std::istreambuf_iterator<char>(file), {});
    const std::vector<std::string> names = launcher.ui().scripts().functionNames();
    std::string missing;
    for (const std::string& name : names) {
        if (guide.find("`" + name + "(") == std::string::npos) {
            missing += name + " ";
        }
    }
    check(names.size() > 40 && missing.empty(), ("docs/modding.md has all of the program's functions " + missing).c_str());
    std::string too_many;
    for (const char* const module : {"setup.", "online.", "game.", "camera."}) {
        for (std::size_t at = guide.find("`" + std::string(module)); at != std::string::npos; at = guide.find("`" + std::string(module), at + 1)) {
            const std::string name = guide.substr(at + 1, guide.find_first_of("(`", at + 1) - at - 1);
            if (std::ranges::find(names, name) == names.end()) {
                too_many += name + " ";
            }
        }
    }
    check(too_many.empty(), ("and no others " + too_many).c_str());
}

// A menu that a script makes, with everything that a menu can have, in a window.
void testScriptMenu(SDL_Window* window, SDL_Renderer* renderer, const std::string& folder) {
    namespace fs = std::filesystem;
    const fs::path place_of_mods = fs::path(folder) / "menu_mods";
    const auto write = [&](const std::string& script) {
        fs::create_directories(place_of_mods / "mods/test");
        std::ofstream(place_of_mods / "mods/test/mod.json") << R"({ "id": "test", "version": 1, "name": "Test", "kind": "visual" })";
        std::ofstream(place_of_mods / "mods/test/ui.lua") << script;
    };
    write(R"(
        used, number, typed, changed, wheel, clicked = "", 5, "", 0, 0, 0
        menu.add("test:long", { title = "Long", look = Look.PAGE, status = function() return used .. " " .. number .. " " .. typed .. " " .. changed end, rows = function()
            local rows = {
                { kind = Row.HEADING, label = "Heading" },
                { kind = Row.INFO, label = "Info", right = "right" },
                { kind = Row.ACTION, label = "First", on_use = function() used = "first" end },
                { kind = Row.ACTION, label = "Off", is_enabled = false, on_use = function() used = "off" end },
                { kind = Row.CHOICE, label = "Choice", value = changed, on_change = function(d) changed = changed + d end },
                { kind = Row.SLIDER, label = "Slider", value = number, min = 0, max = 10, step = 1, on_change = function(n) number = n end },
                { kind = Row.TEXT, label = "Text", text = typed, max_length = 5, on_text = function(t) typed = t end, on_use = function() used = "text" end },
                { kind = Row.SPACE },
            }
            for i = 1, 100 do rows[#rows + 1] = { kind = Row.ACTION, label = "Row " .. i, on_use = function() used = "row " .. i menu.showMessage("Used " .. i) end } end
            return rows
        end })
        menu.add("test:panel", { title = "Panel", on_wheel = function(d) wheel = wheel + d end, on_click = function(x, y) clicked = clicked + 1 end,
                                 rows = function() return { { kind = Row.INFO, label = wheel .. " " .. clicked } } end })
        menu.add("test:broken", { rows = function() return { { kind = Row.ACTION, label = 1 .. nil } } end })
    )");
    Settings settings;
    GameUi ui(settings, place_of_mods);
    ui.load();
    WindowPlace place(window, renderer);
    ScriptMenu menu(ui, place, {});
    const auto mouseEvent = [&](Uint32 type, float x, float y) {
        int height = 0;
        SDL_GetWindowSize(window, nullptr, &height);
        SDL_Event event = {};
        event.type = type;
        if (type == SDL_EVENT_MOUSE_MOTION) {
            event.motion.x = x * height / 1080.0f;
            event.motion.y = y * height / 1080.0f;
        } else {
            event.button.button = SDL_BUTTON_LEFT;
            event.button.x = x * height / 1080.0f;
            event.button.y = y * height / 1080.0f;
        }
        menu.handleEvent(event);
    };
    const auto click = [&](float x, float y) {
        mouseEvent(SDL_EVENT_MOUSE_BUTTON_DOWN, x, y);
        mouseEvent(SDL_EVENT_MOUSE_BUTTON_UP, x, y);
    };
    const auto key = [&](SDL_Keycode code) {
        SDL_Event event = {};
        event.type = SDL_EVENT_KEY_DOWN;
        event.key.key = code;
        event.key.scancode = SDL_GetScancodeFromKey(code, nullptr);
        menu.handleEvent(event);
    };
    const auto wheel = [&](float up) {
        SDL_Event event = {};
        event.type = SDL_EVENT_MOUSE_WHEEL;
        event.wheel.y = up;
        menu.handleEvent(event);
    };
    const auto status = [&] { return ui.scripts().menu("test:long")->status; };
    const auto isInSight = [&](int row) {
        const SDL_FRect rect = menu.rowRect(row);
        return rect.y >= 160 && rect.y + rect.h <= 960;
    };
    const auto picture = [&](const std::string& name) {
        for (const SDL_Point size : {SDL_Point{1280, 720}, SDL_Point{1024, 768}, SDL_Point{2560, 1080}}) {
            SDL_SetWindowSize(window, size.x, size.y);
            SDL_SyncWindow(window);
            SDL_PumpEvents();
            SDL_SetRenderDrawColorFloat(renderer, 0.2f, 0.3f, 0.4f, 1);
            SDL_RenderClear(renderer);
            ScreenPainter painter(renderer, static_cast<float>(size.y) / 1080.0f);
            menu.draw(painter);
            SDL_Surface* const shown = SDL_RenderReadPixels(renderer, nullptr);
            check(shown != nullptr && SDL_SavePNG(shown, (folder + "/" + name + "_" + std::to_string(size.x) + ".png").c_str()), name.c_str());
            SDL_DestroySurface(shown);
        }
        SDL_SetWindowSize(window, 1280, 720);
        SDL_SyncWindow(window);
    };

    ui.scripts().open("test:long");
    check(menu.selectedRow() == 2, "the first row that can be used is selected");
    const auto pointAt = [&](const SDL_FRect& rect) { mouseEvent(SDL_EVENT_MOUSE_MOTION, rect.x + rect.w / 2, rect.y + rect.h / 2); };
    pointAt(menu.rowRect(4));
    check(highlightsOf(menu) == std::vector<std::string>{"row 4"}, "the row under the mouse is highlighted");
    pointAt(menu.closeRect());
    check(highlightsOf(menu) == std::vector<std::string>{"close"}, "on the cross only that is, and no row");
    pointAt({0, 0, 2, 2});
    check(highlightsOf(menu).empty(), "beside it nothing");
    key(SDLK_DOWN);
    check(highlightsOf(menu) == std::vector<std::string>{"row 4"}, "then a key shows again where one was");
    pointAt(menu.rowRect(2));
    key(SDLK_RETURN);
    check(status().starts_with("first"), "Enter uses it");
    key(SDLK_DOWN);
    key(SDLK_RETURN);
    check(status().starts_with("first"), "a row that is off does nothing");
    key(SDLK_DOWN);
    key(SDLK_RIGHT);
    key(SDLK_RIGHT);
    key(SDLK_LEFT);
    check(status().ends_with(" 1"), "keys change a choice");
    key(SDLK_DOWN);
    key(SDLK_RIGHT);
    check(status() == "first 6  1", "and a slider by one step");
    const SDL_FRect slider = menu.valueRect(5);
    const float slider_y = slider.y + slider.h / 2;
    mouseEvent(SDL_EVENT_MOUSE_BUTTON_DOWN, slider.x + 40, slider_y);
    mouseEvent(SDL_EVENT_MOUSE_MOTION, slider.x + 1000, slider_y + 300);
    check(status() == "first 10  1", "the mouse drags it, and may leave the row");
    mouseEvent(SDL_EVENT_MOUSE_BUTTON_UP, slider.x + 1000, slider_y);
    mouseEvent(SDL_EVENT_MOUSE_MOTION, slider.x + 40, slider_y);
    check(status() == "first 10  1", "until the button is let go");
    picture("script_menu");
    key(SDLK_DOWN);
    SDL_Event text = {};
    text.type = SDL_EVENT_TEXT_INPUT;
    text.text.text = "abcdefg";
    check(SDL_TextInputActive(window), "a text's row listens for letters");
    menu.handleEvent(text);
    check(status() == "first 10 abcde 1", "a text takes as many letters as it may have");
    key(SDLK_BACKSPACE);
    key(SDLK_RETURN);
    check(status() == "text 10 abcd 1", "Enter uses what is typed");
    key(SDLK_DOWN);
    check(!SDL_TextInputActive(window) && menu.selectedRow() == 8, "the next row, after the space, doesn't listen");

    check(!isInSight(107), "100 rows don't fit");
    key(SDLK_UP);
    for (int i = 0; i < 5; i++) {
        key(SDLK_UP);
    }
    check(menu.selectedRow() == 107 && isInSight(107), "from the first one up it is the last, which is scrolled to");
    key(SDLK_RETURN);
    check(status().starts_with("row 100"), "and works");
    picture("script_menu_end");
    wheel(1);
    check(isInSight(104) && !isInSight(107), "the wheel scrolls");
    const SDL_FRect row = menu.rowRect(100);
    click(row.x + 100, row.y + 20);
    check(status().starts_with("row 93"), "a click uses the row that is there now");
    const float bar = row.x + row.w - 5;
    mouseEvent(SDL_EVENT_MOUSE_BUTTON_DOWN, bar, 900);
    mouseEvent(SDL_EVENT_MOUSE_MOTION, bar - 200, 100);
    check(isInSight(0) && !isInSight(50), "the bar is dragged to the top");
    mouseEvent(SDL_EVENT_MOUSE_MOTION, bar - 200, 560);
    check(!isInSight(0) && isInSight(54), "and to the middle");
    mouseEvent(SDL_EVENT_MOUSE_BUTTON_UP, bar, 560);
    for (int i = 0; i < 3; i++) {
        SDL_Event event = {};
        event.type = SDL_EVENT_GAMEPAD_BUTTON_DOWN;
        event.gbutton.button = SDL_GAMEPAD_BUTTON_DPAD_DOWN;
        menu.handleEvent(event);
    }
    check(isInSight(menu.selectedRow()), "the gamepad scrolls to what it selects");

    ui.scripts().open("test:panel");
    wheel(-1);
    key(SDLK_RETURN);
    click(10, 10);
    check(menu.rows()[0].label == "1 2", "a menu can take the wheel and the clicks itself");
    picture("script_panel");
    key(SDLK_ESCAPE);
    check(menu.rows().size() == 108 && isInSight(menu.selectedRow()), "Escape goes back to the one below, to the same row");

    s_warnings.clear();
    ui.scripts().open("test:broken");
    check(menu.rows().size() == 1 && !s_warnings.empty(), "a broken menu has one row, and the log says why");
    picture("script_broken");
    key(SDLK_RETURN);
    check(menu.rows().size() == 108, "which goes back");
    s_warnings.clear();
    key(SDLK_ESCAPE);
    check(!menu.isOpen(), "and Escape closes the last one");

    // Online the host's mods count.
    Mod hosts;
    hosts.info.id = "hosts";
    hosts.info.version = 1;
    hosts.files["ui.lua"] = "hud.add('hosts:piece', function() end)";
    ui.useHostMods({hosts});
    check(ui.scripts().hudNames() == std::vector<std::string>{"hosts:piece"} && ui.scripts().hasMenu("test:long"), "a host's mod comes along, and one's own look stays");
    ui.useOwnMods();
    check(ui.scripts().hudNames().empty(), "until the game is left");
    fs::remove_all(place_of_mods);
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
    first.player_names[0] = "Ann";
    saveSettings(file, first);
    second.controls.players[2].rumble = RUMBLE_LIGHT;
    saveSettings(same_file, second);
    first.player_count = 3;
    saveSettings(file, first);
    second.devices[1] = DEVICE_MOUSE;
    saveSettings(same_file, second);
    const Settings both = loadSettings(file);
    check(both.volume == 3 && both.player_names[0] == "Ann" && both.controls.players[2].rumble == RUMBLE_LIGHT &&
              both.player_count == 3 && both.devices[1] == DEVICE_MOUSE,
          "two programs keep each other's settings");
    SDL_RemovePath(file.c_str());
}

// What Enter and A do now, as the line at the bottom says, and whether it is the gamepad's.
void testHints(Launcher& launcher, SDL_Window* window) {
    SettingsMenu& menu = launcher.settingsMenu();
    const auto shows = [&](const char* text) {
        s_drawn.clear();
        watchDrawnText(onDrawnText);
        launcher.draw(1.0f);
        watchDrawnText(nullptr);
        return std::ranges::any_of(s_drawn, [&](const ShownText& drawn) { return drawn.text == text && drawn.place.y > 980.0f; });
    };
    mouseTo(launcher, window, menu.tabRect(TAB_GRAPHICS), 0.5f, SDL_BUTTON_LEFT);
    pressKey(launcher, SDLK_RIGHT);
    check(shows("Click") && shows("Change") && shows("Right click") && shows("Back") && shows("Q") && shows("E") && !shows("LB"), "the hints are for mouse and keyboard");
    pressGamepad(launcher, SDL_GAMEPAD_BUTTON_DPAD_DOWN);
    check(shows("A") && shows("B") && shows("LB") && shows("RB") && !shows("Click") && !shows("Q"), "or for the gamepad, once that is used");
    pushStick(launcher, 5000);
    check(shows("LB"), "a drifting stick changes nothing");
    pressGamepad(launcher, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER);
    check(menu.tab() == TAB_CONTROLS, "RB is the next section, as they say");
    pressGamepad(launcher, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER);
    check(menu.tab() == TAB_GRAPHICS, "and LB the one before");
    mouseTo(launcher, window, menu.rowRect(3), 0.1f, 0);
    check(shows("Click") && !shows("LB"), "moving the mouse brings the mouse's back");
    mouseTo(launcher, window, menu.tabRect(TAB_MODS), 0.5f, SDL_BUTTON_LEFT);
    check(!shows("Click") && shows("Right click"), "where nothing can be changed they don't say so");
}

void openPlayer(Launcher& launcher, SDL_Window* window, int player) {
    SettingsMenu& menu = launcher.settingsMenu();
    mouseTo(launcher, window, menu.tabRect(TAB_CONTROLS), 0.5f, SDL_BUTTON_LEFT);
    for (int added = launcher.raceChoices().player_count; added <= player; added++) {
        mouseTo(launcher, window, menu.playerTabs().addRect(), 0.5f, SDL_BUTTON_LEFT);
    }
    mouseTo(launcher, window, menu.playerTabs().tabRect(player), 0.5f, SDL_BUTTON_LEFT);
}

// Only one thing is highlighted at a time, whatever the mouse or the keys go to.
void testHighlights(Launcher& launcher, SDL_Window* window, const std::function<void(const std::string&)>& savePage) {
    SettingsMenu& menu = launcher.settingsMenu();
    const PlayerTabs& tabs = menu.playerTabs();
    const RaceChoices& choices = launcher.raceChoices();
    const auto pointAt = [&](const SDL_FRect& rect) { mouseTo(launcher, window, rect, 0.5f, 0); };
    const auto clickIn = [&](const SDL_FRect& rect) { mouseTo(launcher, window, rect, 0.5f, SDL_BUTTON_LEFT); };
    const auto isLit = [&](const std::string& name) {
        const std::vector<std::string> found = highlightsOf(menu);
        if (found != std::vector{name}) {
            std::printf("      not %s but %d:", name.c_str(), static_cast<int>(found.size()));
            for (const std::string& other : found) {
                std::printf(" %s", other.c_str());
            }
            std::printf("\n");
        }
        return found == std::vector{name};
    };
    const auto rowName = [](int row) { return "row " + std::to_string(row); };

    bool are_alone = true;
    for (int tab = 0; tab < TAB_COUNT; tab++) {
        clickIn(menu.tabRect(tab));
        are_alone &= isLit("tab " + std::to_string(tab));
        if (tab == TAB_ABOUT || tab == TAB_CONTROLS) {
            continue;
        }
        const int row = menu.selectedRow();
        pointAt(menu.rowRect(row));
        are_alone &= isLit(rowName(row));
        for (int other = 0; other < TAB_COUNT; other++) {
            pointAt(menu.tabRect(other));
            are_alone &= isLit("tab " + std::to_string(other)) && menu.tab() == tab;
        }
        pointAt(menu.closeRect());
        are_alone &= isLit("close");
        pointAt(menu.rowRect(row));
        are_alone &= isLit(rowName(row));
    }
    check(are_alone, "in every section either a row, a section or the cross is highlighted, never two");

    clickIn(menu.tabRect(TAB_GRAPHICS));
    pointAt(menu.rowRect(8));
    pointAt(menu.tabRect(TAB_AUDIO));
    savePage("tab_graphics_pointed");
    pointAt({menu.tabRect(TAB_ABOUT).x + 20, menu.tabRect(TAB_ABOUT).y + 200, 10, 10});
    check(highlightsOf(menu).empty(), "below the sections nothing is highlighted");
    pressKey(launcher, SDLK_DOWN);
    check(isLit("row 8"), "and a key shows again which row it was");
    pressKey(launcher, SDLK_DOWN);
    check(isLit("row 9"), "from where the next one goes on");
    pointAt(menu.tabRect(TAB_GRAPHICS));
    pressKey(launcher, SDLK_RIGHT);
    check(isLit("row 9"), "right from the open section goes back to the same row");
    pointAt(menu.tabRect(TAB_AUDIO));
    pressKey(launcher, SDLK_UP);
    check(isLit("tab " + std::to_string(TAB_BUGS)) && menu.tab() == TAB_BUGS, "up and down go on from the section under the mouse");
    pointAt(menu.tabRect(TAB_AUDIO));
    pressGamepad(launcher, SDL_GAMEPAD_BUTTON_SOUTH);
    check(isLit("row 1") && menu.tab() == TAB_AUDIO, "and A opens it");
    pressGamepad(launcher, SDL_GAMEPAD_BUTTON_DPAD_UP);
    check(isLit("tab " + std::to_string(TAB_AUDIO)), "with the gamepad the row's highlight goes too when it goes to the sections");
    pressGamepad(launcher, SDL_GAMEPAD_BUTTON_DPAD_RIGHT);
    check(isLit("row 1"), "and comes back");
    clickIn(menu.tabRect(TAB_BUGS));
    pointAt(menu.rowRect(4));
    pointAt(menu.scrollBarRect());
    check(isLit("scroll bar"), "the scroll bar is highlighted alone");
    pointAt(menu.rowRect(4));
    check(isLit("row 4"), "and the row again after it");

    // The players' tabs, and the rows of one.
    launcher.raceChoices().player_count = 2;
    clickIn(menu.tabRect(TAB_CONTROLS));
    are_alone = isLit("tab " + std::to_string(TAB_CONTROLS));
    pointAt(tabs.tabRect(1));
    are_alone &= isLit("player 1") && menu.shownPlayer() == 0;
    pointAt(menu.tabRect(TAB_AUDIO));
    are_alone &= isLit("tab " + std::to_string(TAB_AUDIO));
    pressKey(launcher, SDLK_DELETE);
    are_alone &= choices.player_count == 2;  // a player who isn't highlighted isn't removed
    pointAt(tabs.crossRect(1));
    are_alone &= isLit("cross 1");
    pointAt(tabs.addRect());
    are_alone &= isLit("add");
    pointAt(menu.closeRect());
    are_alone &= isLit("close");
    pointAt(tabs.tabRect(0));
    are_alone &= isLit("player 0");
    check(are_alone, "nor two of the players' tabs and what is around them");
    clickIn(tabs.tabRect(0));
    pointAt(menu.rowRect(2));
    are_alone = isLit("row 2");
    pointAt(menu.tabRect(TAB_CONTROLS));
    are_alone &= isLit("tab " + std::to_string(TAB_CONTROLS));
    const int control = menu.findControl(N64_Z);
    clickIn(menu.controlRect(control, 0));
    are_alone &= menu.isListening() && isLit(rowName(control));
    pointAt(menu.tabRect(TAB_AUDIO));
    turnWheel(launcher, -1);
    are_alone &= menu.isListening() && isLit(rowName(control));
    pressKey(launcher, SDLK_ESCAPE);
    check(are_alone, "nor in a player's rows, also while it waits for a key");
    pointAt(menu.controlRect(control, 0));
    pressKey(launcher, SDLK_ESCAPE);
    check(isLit("player 0") && menu.isOpen(), "Escape goes from the rows to the player's tab");
    launcher.raceChoices().player_count = 1;
}

// All players' controls as they begin, but with the right stick on the C buttons and the mouse left alone: what most tests press.
Controls n64Controls() {
    Controls controls;
    for (PlayerControls& own : controls.players) {
        own.rumble = RUMBLE_FULL;
        own.right_stick = RIGHT_STICK_FIGHTS;
        own.has_mouse_look = false;
    }
    return controls;
}

// The section Dev: rows and keys that a player may not want.
void testDev(Launcher& launcher, SDL_Window* window) {
    Settings& settings = launcher.settings();
    const Settings first;
    check(!first.shows_world_editor && !first.shows_animation_maker && !first.shows_object_editor && !first.has_debug_panel && !first.has_lights_key, "the tools for mods are off at first");
    bool all_switch = true;
    for (const auto& [name, setting] : {std::pair{"World Editor", &Settings::shows_world_editor}, {"Animation Maker", &Settings::shows_animation_maker}, {"Object Editor", &Settings::shows_object_editor},
                                        {"Debug panel (F3)", &Settings::has_debug_panel}, {"All lights (F4)", &Settings::has_lights_key}}) {
        const bool was_on = settings.*setting;
        clickChoice(launcher, window, name, was_on ? "Off" : "On");
        all_switch &= settings.*setting != was_on;
        clickChoice(launcher, window, name, was_on ? "On" : "Off");
        all_switch &= settings.*setting == was_on;
    }
    check(all_switch, "each tool for mods can be switched");
    const int before = launcher.ui().loadNumber();
    SettingsMenu& menu = launcher.settingsMenu();
    mouseTo(launcher, window, menu.rowRect(menu.findRow("Read the mods again")), 0.2f, SDL_BUTTON_LEFT);
    check(launcher.ui().loadNumber() != before, "the mods can be read again");
}

// The players' tabs, and what each has under his.
void testControls(Launcher& launcher, SDL_Window* window, const std::function<void(const std::string&)>& savePage) {
    constexpr int ON_PLAYERS = -2;
    enum { KEY, GAMEPAD };
    SettingsMenu& menu = launcher.settingsMenu();
    const PlayerTabs& tabs = menu.playerTabs();
    const RaceChoices& choices = launcher.raceChoices();
    const Controls& controls = launcher.settings().controls;
    const auto clickIn = [&](const SDL_FRect& rect) { mouseTo(launcher, window, rect, 0.5f, SDL_BUTTON_LEFT); };
    const auto clickControl = [&](int input, int column) {
        menu.scrollTo(menu.findControl(input));
        clickIn(menu.controlRect(menu.findControl(input), column));
    };

    launcher.raceChoices().player_count = 3;  // as the race page does it
    clickIn(menu.tabRect(TAB_CONTROLS));
    check(choices.player_count == 3 && menu.shownPlayer() == 0 && menu.findRow("Rumble") > 0, "the first player's tab is open");
    savePage("tab_controls_3");
    clickIn(tabs.crossRect(2));
    savePage("tab_controls_2");
    clickIn(tabs.tabRect(1));
    check(menu.shownPlayer() == 1, "a click opens another one's");
    pressKey(launcher, SDLK_DELETE);
    check(choices.player_count == 1, "a click on the cross and Delete remove a player");
    clickIn(tabs.crossRect(0));
    pressKey(launcher, SDLK_DELETE);
    check(choices.player_count == 1 && menu.isOpen(), "but never the first one");
    launcher.raceChoices().is_count_fixed = true;
    clickIn(tabs.addRect());
    check(choices.player_count == 1, "in an online game nobody can be added");
    launcher.raceChoices().is_count_fixed = false;
    clickIn(tabs.tabRect(0));
    savePage("tab_controls_1");
    check(tabs.tabRect(0).x > menu.tabRect(0).x + menu.tabRect(0).w && tabs.tabRect(3).x + tabs.tabRect(3).w < menu.closeRect().x, "the tabs are between the sections and the cross");

    // With the gamepad alone.
    pressGamepad(launcher, SDL_GAMEPAD_BUTTON_DPAD_RIGHT);
    check(menu.shownPlayer() == 0 && highlightsOf(menu) == std::vector<std::string>{"add"}, "right goes to Add player");
    pressGamepad(launcher, SDL_GAMEPAD_BUTTON_SOUTH);
    check(choices.player_count == 2 && menu.shownPlayer() == 1 && menu.selectedRow() == ON_PLAYERS, "A adds one and opens his tab");
    pressGamepad(launcher, SDL_GAMEPAD_BUTTON_DPAD_LEFT);
    check(menu.shownPlayer() == 0, "left opens the first player's");
    for (int i = 0; i < 2; i++) {
        pressGamepad(launcher, SDL_GAMEPAD_BUTTON_DPAD_RIGHT);
        pressGamepad(launcher, SDL_GAMEPAD_BUTTON_DPAD_RIGHT);
        pressGamepad(launcher, SDL_GAMEPAD_BUTTON_SOUTH);
    }
    check(choices.player_count == 4 && !tabs.canAdd() && menu.shownPlayer() == 3, "four is the most");
    pressGamepad(launcher, SDL_GAMEPAD_BUTTON_DPAD_RIGHT);
    check(menu.shownPlayer() == 3 && highlightsOf(menu) == std::vector<std::string>{"player 3"}, "then there is nothing to add one with");
    savePage("tab_controls_4");
    pressGamepad(launcher, SDL_GAMEPAD_BUTTON_DPAD_UP);
    check(menu.selectedRow() == -1, "up from the tabs are the sections");
    pressGamepad(launcher, SDL_GAMEPAD_BUTTON_DPAD_RIGHT);
    check(menu.selectedRow() == ON_PLAYERS && menu.shownPlayer() == 3, "right goes back to the same tab");
    pressGamepad(launcher, SDL_GAMEPAD_BUTTON_SOUTH);
    check(menu.selectedRow() == 1, "A goes to the player's rows");
    pressGamepad(launcher, SDL_GAMEPAD_BUTTON_DPAD_UP);
    check(menu.selectedRow() == ON_PLAYERS, "up from the first one is the tab again");
    pressGamepad(launcher, SDL_GAMEPAD_BUTTON_DPAD_DOWN);
    check(menu.selectedRow() == 1, "and down the first row");
    pressGamepad(launcher, SDL_GAMEPAD_BUTTON_DPAD_DOWN);
    pressGamepad(launcher, SDL_GAMEPAD_BUTTON_EAST);
    check(menu.selectedRow() == ON_PLAYERS && menu.isOpen() && menu.shownPlayer() == 3, "B goes from any row to the tab");
    openPlayer(launcher, window, 2);
    mouseTo(launcher, window, menu.rowRect(2), 0.5f, 0);
    mouseTo(launcher, window, menu.rowRect(2), 0.5f, SDL_BUTTON_RIGHT);
    check(menu.isOpen() && menu.selectedRow() == ON_PLAYERS, "right click too");
    mouseTo(launcher, window, menu.rowRect(2), 0.5f, SDL_BUTTON_RIGHT);
    check(!menu.isOpen(), "and once more closes the settings");
    menu.open(KEYS_AND_MOUSE);

    // Devices, which are the race page's.
    openPlayer(launcher, window, 1);
    savePage("tab_controls_setup");
    clickChoice(launcher, window, "Rides with", ">");
    check(choices.players[1].device == DEVICE_KEYS, "the arrows change the device");
    pressKey(launcher, SDLK_DOWN);
    pressKey(launcher, SDLK_RETURN);
    check(menu.isListening(), "one can also press something on the device");
    clickIn(menu.rowRect(5));
    check(!menu.isListening() && choices.players[1].device == DEVICE_MOUSE, "a click takes the mouse");
    pressKey(launcher, SDLK_RETURN);
    pressKey(launcher, SDLK_SPACE);
    check(choices.players[1].device == DEVICE_KEYS, "a key the keyboard");
    pressKey(launcher, SDLK_RETURN);
    pressKey(launcher, SDLK_ESCAPE);
    check(!menu.isListening() && menu.shownPlayer() == 1 && choices.players[1].device == DEVICE_KEYS, "Escape neither");

    launcher.settings().controls.players[1] = n64Controls().players[1];  // who is added begins with the defaults

    // Rumble.
    check(menu.findRow("Rumble") == 3 && controls.players[1].rumble == RUMBLE_FULL, "Rumble is near the top, and Full");
    clickChoice(launcher, window, "Rumble", "Light");
    check(controls.players[1].rumble == RUMBLE_LIGHT && controls.players[0].rumble == RUMBLE_FULL, "each has a strength of his own");

    // The right stick.
    const int punch = menu.findControl(N64_C_RIGHT);
    const std::string on_stick = menu.row(punch).right;
    clickChoice(launcher, window, "Right stick", "Camera");
    check(controls.players[1].right_stick == RIGHT_STICK_CAMERA && controls.players[0].right_stick == RIGHT_STICK_FIGHTS, "the right stick moves one player's camera");
    check(menu.row(punch).right != on_stick && menu.row(punch).right == padLabel({SDL_GAMEPAD_BUTTON_EAST}), "and the punch is shown on its new button");
    savePage("tab_controls_stick");
    clickControl(N64_L, GAMEPAD);
    pushStick(launcher, 30000, SDL_GAMEPAD_AXIS_RIGHTX);
    check(menu.isListening() && controls.players[1].camera_pad == n64Controls().players[1].camera_pad, "no move can be put on that stick now");
    savePage("tab_controls_stick_taken");
    pushStick(launcher, 0, SDL_GAMEPAD_AXIS_RIGHTX);
    pressGamepad(launcher, SETTINGS_BUTTON);
    check(menu.isListening() && menu.isOpen() && controls.players[1].camera_pad == n64Controls().players[1].camera_pad, "nor on Back, which opens the settings");
    savePage("tab_controls_back_taken");
    pressKey(launcher, SDLK_ESCAPE);
    check(menu.row(menu.findControl(N64_B)).right == langText("keys.none"), "the second brake is on nothing there");
    clickChoice(launcher, window, "Right stick", "Flipped");
    check(controls.players[1].right_stick == RIGHT_STICK_CAMERA_FLIPPED, "or with up and down the other way");
    clickChoice(launcher, window, "Right stick", "Fight");
    check(controls.players[1] == [&] { PlayerControls same = n64Controls().players[1]; same.keys = controls.players[1].keys; same.rumble = RUMBLE_LIGHT; return same; }() && menu.row(punch).right == on_stick,
          "back at Fight all is as before");

    // Keys of the first player.
    openPlayer(launcher, window, 0);
    clickControl(N64_A, KEY);
    check(menu.isListening() && menu.row(menu.selectedRow()).input == N64_A, "clicking a key waits for a new one");
    savePage("tab_controls_press");
    pressKey(launcher, SDLK_F1);
    check(menu.isListening() && menu.isOpen() && controls.players[0] == n64Controls().players[0], "F1 can't be taken for it");
    pressKey(launcher, SDLK_ESCAPE);
    check(!menu.isListening() && menu.shownPlayer() == 0 && controls.players[0] == n64Controls().players[0], "Escape cancels it");
    pressKey(launcher, SDLK_RETURN);
    pressKey(launcher, SDLK_RETURN, true);
    check(menu.isListening(), "still holding Enter isn't the new key");
    pressKey(launcher, SDLK_C);
    check(!menu.isListening() && controls.players[0].keys[N64_A] == SDL_SCANCODE_C && controls.players[0].keys[N64_C_DOWN] == SDL_SCANCODE_SPACE,
          "a key in use trades places");
    pressKey(launcher, SDLK_RETURN);
    pressKey(launcher, SDLK_LEFTBRACKET);
    check(controls.players[0].keys[N64_A] == SDL_SCANCODE_LEFTBRACKET, "a free key is taken");
    openPlayer(launcher, window, 1);
    clickControl(N64_Z, KEY);
    pressKey(launcher, SDLK_W);
    check(controls.players[1].keys[N64_Z] == SDL_SCANCODE_W && controls.players[0].keys[N64_Z] == SDL_SCANCODE_UP,
          "a key of another player trades places too");
    savePage("tab_controls_traded");
    pressKey(launcher, SDLK_RETURN);
    pressGamepad(launcher, SDL_GAMEPAD_BUTTON_EAST);
    check(!menu.isListening() && menu.shownPlayer() == 1, "a gamepad can leave the key wait");
    openPlayer(launcher, window, 2);
    clickControl(N64_Z, KEY);
    pressKey(launcher, SDLK_W);
    check(menu.isListening() && controls.players[2].keys[N64_Z] == SDL_SCANCODE_UNKNOWN && controls.players[1].keys[N64_Z] == SDL_SCANCODE_W,
          "who has nothing to trade can't take another's key");
    savePage("tab_controls_refused");
    pressKey(launcher, SDLK_7);
    check(!menu.isListening() && controls.players[2].keys[N64_Z] == SDL_SCANCODE_7, "but a free one");

    // Ours, which the N64 had no button for.
    openPlayer(launcher, window, 0);
    clickControl(LIGHTS_INPUT, KEY);
    pressKey(launcher, SDLK_G);
    check(controls.players[0].keys[LIGHTS_INPUT] == SDL_SCANCODE_G, "the button for the lights can be changed too");
    clickControl(LIGHTS_INPUT, GAMEPAD);
    savePage("tab_controls_lights");
    pressKey(launcher, SDLK_ESCAPE);

    // Buttons of the second player.
    const auto pad_before = controls.players[0].pad;
    openPlayer(launcher, window, 1);
    clickControl(N64_Z, GAMEPAD);
    pushStick(launcher, 30000, SDL_GAMEPAD_AXIS_LEFT_TRIGGER);
    check(controls.players[1].pad[N64_Z].axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER && controls.players[1].pad[N64_R].axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER,
          "a trigger can be chosen, and trades places");
    pressGamepad(launcher, SDL_GAMEPAD_BUTTON_SOUTH);
    pressGamepad(launcher, SDL_GAMEPAD_BUTTON_EAST);
    check(controls.players[1].pad[N64_Z].button == SDL_GAMEPAD_BUTTON_EAST && menu.shownPlayer() == 1, "gamepad B can be chosen");
    const int row = menu.selectedRow();
    pressGamepad(launcher, SDL_GAMEPAD_BUTTON_SOUTH);
    pushStick(launcher, -30000);
    pushStick(launcher, -31000);
    check(controls.players[1].pad[N64_Z] == Controls().players[1].pad[N64_STICK_UP] &&
              controls.players[1].pad[N64_STICK_UP].button == SDL_GAMEPAD_BUTTON_EAST && menu.selectedRow() == row,
          "a stick can be chosen without moving the highlight");
    pushStick(launcher, 0);
    check(controls.players[0].pad == pad_before && controls.players[2].pad == pad_before && controls.players[3].pad == pad_before,
          "nobody else's gamepad has changed");

    // Removing one in the middle.
    const Controls before = controls;
    const std::array<int, MAX_SCREEN_PLAYERS> persons = choices.persons;
    openPlayer(launcher, window, 3);
    clickChoice(launcher, window, "Rumble", "Medium");
    clickIn(tabs.crossRect(1));
    check(menu.shownPlayer() == 2, "the tab that was open stays open");
    check(choices.player_count == 3 && controls.players[0] == before.players[0] && controls.players[1] == before.players[2] && controls.players[2].rumble == RUMBLE_MEDIUM &&
              choices.persons[1] == persons[2] && choices.persons[2] == persons[3],
          "those after a removed player move up with their keys, buttons and rumble");
    clickIn(tabs.addRect());
    check(choices.player_count == 4 && controls.players[3] == Controls().players[3] && choices.persons[3] != persons[1], "who is added starts with the defaults");
    clickIn(tabs.crossRect(3));
    clickIn(tabs.crossRect(2));
    clickIn(tabs.crossRect(1));
    const PlayerControls& second = controls.players[1];
    check(choices.player_count == 1 && second.pad == Controls().players[1].pad && second.keys[N64_STICK_LEFT] == SDL_SCANCODE_LEFT &&
              controls.players[0].keys[N64_Z] == SDL_SCANCODE_UP && second.keys[N64_Z] != SDL_SCANCODE_UP,
          "but doesn't get the key that another one has by now");
    openPlayer(launcher, window, 1);
    clickControl(N64_L, GAMEPAD);
    pressGamepad(launcher, SDL_GAMEPAD_BUTTON_NORTH);
    pressKey(launcher, SDLK_ESCAPE);
}

// Both show and change the same.
void testPlayersAgree(Launcher& launcher, SDL_Window* window, const std::string& settings) {
    constexpr int MAIN_SETTINGS = 2;
    RacePage& page = launcher.racePage();
    const RaceChoices& choices = launcher.raceChoices();
    const auto rowOf = [&](const char* key) { return findRow(page.rows(), langText(key)); };
    const auto click = [&](const char* key) { clickRow(launcher, window, key, 0.5f); };
    const auto valueOf = [&](const char* key) { return page.rows()[rowOf(key)].value; };
    const int device_before = choices.players[1].device;

    mouseToRow(launcher, window, MAIN_SETTINGS, SDL_BUTTON_LEFT);
    openPlayer(launcher, window, 3);
    openPlayer(launcher, window, 1);
    while (choices.players[1].device != DEVICE_KEYS) {
        clickChoice(launcher, window, "Rides with", ">");
    }
    launcher.settingsMenu().close();
    openAllSettings(launcher, window);
    while (valueOf("race.player_shown") != "Player 2") {
        click("race.player_shown");
    }
    check(valueOf("race.players") == "4" && valueOf("race.device") == "Keyboard", "the race's page shows what was chosen in the Controls");
    click("race.device");
    while (choices.player_count != 2) {
        click("race.players");
    }
    pressKey(launcher, SDLK_ESCAPE);
    pressKey(launcher, SDLK_ESCAPE);
    check(!page.isOpen(), "two Escapes lead back to the first screen");
    mouseToRow(launcher, window, MAIN_SETTINGS, SDL_BUTTON_LEFT);
    openPlayer(launcher, window, 1);
    SettingsMenu& menu = launcher.settingsMenu();
    check(choices.player_count == 2 && menu.row(menu.findRow("Rides with")).value == "Mouse", "and the Controls what was chosen there");
    menu.close();
    launcher.raceChoices().players[1].device = device_before;
    launcher.raceChoices().player_count = 3;
    putPlayersInto(launcher.settings(), choices);
    saveSettings(settings, launcher.settings());
}

// A ROM that lies beside the settings is chosen by itself, if there is no other one that can be used.
void testRomBesideGame(SDL_Window* window, SDL_Renderer* renderer, const std::string& rom, const std::string& folder) {
    const std::string place = folder + "/beside", file = place + "/settings.txt", own = place + "/My Game.N64";
    SDL_CreateDirectory((place + "/inside").c_str());
    SDL_SaveFile((place + "/another game.z64").c_str(), "not it", 6);
    SDL_CopyFile(rom.c_str(), (place + "/inside/rom.z64").c_str());
    {
        Launcher launcher(window, renderer, file, folder + "/no_art");
        check(launcher.romStatus() == RomStatus::MISSING && launcher.settings().rom_path.empty(), "another game is not taken, nor what lies in a folder there");
    }
    SDL_CopyFile(rom.c_str(), own.c_str());
    for (const std::string& before : {std::string(), folder + "/gone.z64", place + "/another game.z64"}) {
        Settings settings;
        settings.rom_path = before;
        saveSettings(file, settings);
        Launcher launcher(window, renderer, file, folder + "/no_art");
        check(launcher.romStatus() == RomStatus::READY && launcher.settings().rom_path == own && loadSettings(file).rom_path == own, "the ROM beside the game is chosen and saved");
        check(launcher.selectedRow() == 0, "and one can start at once");
    }
    Settings settings;
    settings.rom_path = rom;
    saveSettings(file, settings);
    check(Launcher(window, renderer, file, folder + "/no_art").settings().rom_path == rom, "one that was chosen stays");
    for (const std::string& path : {own, place + "/another game.z64", place + "/inside/rom.z64", place + "/inside", file, place + "/mod_settings.json", place}) {
        SDL_RemovePath(path.c_str());
    }
}

// How many there are and what each rides with are still known when the program is opened again.
void testPlayersRemembered(SDL_Window* window, SDL_Renderer* renderer, const std::string& rom, const std::string& folder) {
    constexpr int MAIN_SETTINGS = 2;
    const std::string file = folder + "/players.txt";
    Settings before;
    before.rom_path = rom;
    saveSettings(file, before);
    const auto areRemembered = [&](const Launcher& launcher, int count, int device) {
        const Settings saved = loadSettings(file);
        return saved.player_count == count && saved.devices[1] == device && saved == launcher.settings();
    };
    {
        Launcher launcher(window, renderer, file, folder + "/no_art");
        check(launcher.raceChoices().player_count == 1 && launcher.raceChoices().players[1].device == DEVICE_AUTOMATIC, "at first there is one player");
        SettingsMenu& menu = launcher.settingsMenu();
        mouseToRow(launcher, window, MAIN_SETTINGS, SDL_BUTTON_LEFT);
        openPlayer(launcher, window, 2);
        check(areRemembered(launcher, 3, DEVICE_AUTOMATIC), "a player added in the Controls is saved at once");
        openPlayer(launcher, window, 1);
        clickChoice(launcher, window, "Rides with", ">");
        check(areRemembered(launcher, 3, DEVICE_KEYS), "a device chosen there too");
        pressKey(launcher, SDLK_DOWN);
        pressKey(launcher, SDLK_RETURN);
        mouseTo(launcher, window, menu.rowRect(5), 0.5f, SDL_BUTTON_LEFT);
        check(areRemembered(launcher, 3, DEVICE_MOUSE), "and one that was found by pressing something on it");
    }
    {
        Launcher launcher(window, renderer, file, folder + "/no_art");
        const RaceChoices& choices = launcher.raceChoices();
        check(choices.player_count == 3 && choices.players[1].device == DEVICE_MOUSE && choices.players[2].device == DEVICE_AUTOMATIC,
              "the next start has the same players and devices");
        const auto click = [&](const char* key) { clickRow(launcher, window, key, 0.5f); };
        openAllSettings(launcher, window);
        check(choices.player_count == 3 && choices.players[1].device == DEVICE_MOUSE, "opening the race's page keeps them");
        click("race.player_shown");
        click("race.device");
        click("race.players");
        check(areRemembered(launcher, 4, DEVICE_GAMEPAD), "what is chosen on the race's page is saved too");
    }
    const auto load = [&](const std::string& text) {
        SDL_SaveFile(file.c_str(), text.data(), text.size());
        return loadSettings(file);
    };
    const Settings nonsense = load("player_count=9\ndevice1=keys\ndevice2=-1\ndevice3=99\ndevice4=2x\n");
    check(nonsense == Settings() && load("player_count=0\n") == Settings() && load("player_count=\n") == Settings(), "what makes no sense is ignored");
    SDL_RemovePath(file.c_str());
}

// Files from before each player had controls of his own.
void testOldControls(const std::string& folder) {
    const std::string file = folder + "/old_settings.txt";
    const auto load = [&](const std::string& text) {
        SDL_SaveFile(file.c_str(), text.data(), text.size());
        return loadSettings(file);
    };
    const auto rumbles = [](const Settings& settings, int wanted) {
        return std::ranges::all_of(settings.controls.players, [wanted](const PlayerControls& controls) { return controls.rumble == wanted; });
    };
    check(rumbles(load("rumble=1\n"), RUMBLE_FULL) && rumbles(load("rumble=0\n"), RUMBLE_OFF) && rumbles(load(""), RUMBLE_LIGHT),
          "an old file's rumble is Full or Off for everybody");
    check(load("rumble1=1\nrumble2=2\n").controls.players[0].rumble == RUMBLE_LIGHT, "a new one's is each player's own");

    const Settings old = load("key1_a=X\nkey1_c_left=Space\nkey2_z=8\npad_b=x\npad_z=leftx-\nrumble=0\n");
    const Controls& controls = old.controls;
    const Controls defaults;
    check(controls.players[0].keys[N64_A] == SDL_SCANCODE_X && controls.players[1].keys[N64_Z] == SDL_SCANCODE_8 &&
              controls.players[0].keys[N64_Z] == defaults.players[0].keys[N64_Z],
          "changed keys go to the first and the second player");
    check(std::ranges::all_of(controls.players, [](const PlayerControls& own) {
              return own.pad[N64_B].button == SDL_GAMEPAD_BUTTON_WEST && own.pad[N64_Z] == PadInput{SDL_GAMEPAD_BUTTON_INVALID, SDL_GAMEPAD_AXIS_LEFTX, -1};
          }), "changed buttons go to everybody");
    check(saveSettings(file, old) && loadSettings(file) == old, "saved as a new file it stays the same");

    // From before there was a button for the lights.
    const auto keyOfLights = [](const Settings& settings, int player) { return settings.controls.players[player].keys[LIGHTS_INPUT]; };
    const Settings usual = load("key1_l=Q\npad1_l=leftshoulder\n"), taken = load("key1_l=H\nkey1_r=U\npad1_l=leftstick\n");
    check(keyOfLights(usual, 0) == SDL_SCANCODE_H && keyOfLights(usual, 1) == SDL_SCANCODE_U && usual == Settings(), "an old file gets the button for the lights");
    check(keyOfLights(taken, 0) == SDL_SCANCODE_UNKNOWN && keyOfLights(taken, 1) == SDL_SCANCODE_UNKNOWN && taken.controls.players[0].pad[LIGHTS_INPUT] == PadInput() &&
              taken.controls.players[1].pad[LIGHTS_INPUT] == defaults.players[1].pad[LIGHTS_INPUT],
          "but not where the player has put something else on it");
    check(saveSettings(file, taken) && loadSettings(file) == taken, "and saved it stays so");
    SDL_RemovePath(file.c_str());

    // Who has moved up without keys has none after a start either.
    Settings moved;
    RaceChoices choices;
    choices.player_count = 3;
    removePlayer(choices, moved.controls, 1);
    saveSettings(file, moved);
    check(!hasKeys(moved.controls.players[1]) && loadSettings(file) == moved, "no keys are remembered too");
    SDL_RemovePath(file.c_str());
}

void testSettings(SDL_Window* window, SDL_Renderer* renderer, const std::string& settings,
                  const std::string& folder, const std::string& art) {
    constexpr int MAIN_SETTINGS = 2;
    Settings expected;
    {
        Launcher launcher(window, renderer, settings, art);
        SettingsMenu& menu = launcher.settingsMenu();
        const Settings& now = launcher.settings();
        const auto choose = [&](const char* label, const char* choice) { clickChoice(launcher, window, label, choice); };
        const auto savePage = [&](const std::string& name) {
            savePicture(launcher, window, renderer, 1024, 768, folder + "/" + name + "_4x3.png");
            savePicture(launcher, window, renderer, 1920, 1080, folder + "/" + name + "_16x9.png");
            savePicture(launcher, window, renderer, 1280, 720, folder + "/" + name + "_720.png");
            savePicture(launcher, window, renderer, 3840, 2160, folder + "/" + name + "_4k.png");
            SDL_SetWindowSize(window, 1920, 1080);
            SDL_SyncWindow(window);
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
        pressKey(launcher, SDLK_RIGHT);
        pressKey(launcher, SDLK_RETURN);
        mouseTo(launcher, window, menu.rowRect(0), 0.5f, SDL_BUTTON_LEFT);
        check(menu.tab() == TAB_ABOUT && menu.selectedRow() == -1, "About has nothing to select");
        pressGamepad(launcher, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER);
        check(menu.tab() == TAB_DEV && menu.selectedRow() == 1, "what makers of mods need is before it");
        savePage("tab_dev");
        testDev(launcher, window);
        pressGamepad(launcher, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER);
        check(menu.tab() == TAB_IMPORTERS && menu.selectedRow() == 1, "the importers are before that, with the first one below the heading");
        pressGamepad(launcher, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER);
        check(menu.tab() == TAB_MODS && menu.selectedRow() == 1, "and before them the mods");
        savePage("tab_mods");
        pressGamepad(launcher, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER);
        pressGamepad(launcher, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER);
        pressGamepad(launcher, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER);
        pressKey(launcher, SDLK_DOWN);
        check(menu.tab() == TAB_GAMEPLAY && menu.selectedRow() == -1, "up and down among the sections change them, round the end");
        pressKey(launcher, SDLK_DOWN, true);
        check(menu.tab() == TAB_GAMEPLAY, "holding down doesn't rush through them");
        pressKey(launcher, SDLK_RIGHT);
        check(menu.selectedRow() == 1, "right goes to the first row below the heading");
        pressKey(launcher, SDLK_UP);
        check(menu.selectedRow() == -1, "and up from there back to the sections");
        pressGamepad(launcher, SDL_GAMEPAD_BUTTON_SOUTH);
        check(menu.selectedRow() == 1, "the gamepad's A opens a section too");

        choose("Background input", "On");
        check(now.background_input, "clicking a choice chooses it");
        choose("Background input", "On");
        check(now.background_input, "clicking it again changes nothing");
        pressKey(launcher, SDLK_RIGHT, true);
        check(now.background_input, "holding right doesn't flick it");
        choose("Save state slots", "4");
        check(now.save_slots == 4, "any of them, not only the next");
        choose("Save state slots", "10");
        pressKey(launcher, SDLK_LEFT);
        check(now.save_slots == SAVE_SLOTS_MAX - 1, "left goes back");
        mouseTo(launcher, window, menu.rowRect(menu.selectedRow()), 0.05f, SDL_BUTTON_LEFT);
        pressKey(launcher, SDLK_RETURN);
        check(now.save_slots == 1, "a click on the name and Enter go on, and past the last is the first");
        choose("HUD", "Plain");
        check(now.hud == 1, "the HUD is chosen with a click");
        const Settings before = now;
        for (const char* label : {"Language"}) {
            mouseTo(launcher, window, menu.rowRect(menu.findRow(label)), 0.9f, SDL_BUTTON_LEFT);
        }
        check(now == before && menu.isOpen(), "what can't be used yet does nothing");
        mouseTo(launcher, window, menu.rowRect(menu.findRow("Discord rich presence")), 0.05f, SDL_BUTTON_LEFT);
        check(now.discord_presence == !HAS_DISCORD_APP, "Discord is switched off with a click, if we have an app there");
        launcher.settings().discord_presence = true;

        mouseTo(launcher, window, menu.tabRect(TAB_GRAPHICS), 0.5f, SDL_BUTTON_LEFT);
        check(menu.tab() == TAB_GRAPHICS, "clicking a tab opens it");
        savePage("tab_graphics");
        const int heading = menu.findRow("Game graphics");
        mouseTo(launcher, window, menu.rowRect(heading - 1), 0.1f, 0);
        pressKey(launcher, SDLK_DOWN);
        check(menu.selectedRow() == heading + 1, "a heading is stepped over");
        choose("Anti-aliasing", "8x");
        choose("Internal resolution", "<");
        choose("Detail distance", "Far");
        choose("Draw distance", "No limit");
        choose("Aspect ratio", "Fill the window");
        choose("Texture filtering", "Sharp");
        choose("Show frame rate", "On");
        check(now.anti_aliasing == 8 && now.internal_resolution == 8 && now.detail_distance == 1 && now.show_frame_rate && now.draw_distance == 2,
              "the graphics choices change");
        check(now.aspect_ratio == 1 && now.texture_filter == 2, "aspect ratio and texture filtering change");
        choose("Window mode", "Fullscreen");
        check(now.fullscreen && menu.row(menu.findRow("Window size")).kind == RowKind::UNUSABLE,
              "fullscreen has no window size");
        pressKey(launcher, SDLK_F11);
        check(!now.fullscreen, "F11 goes back to a window");
        SDL_SetWindowSize(window, 800, 600);
        SDL_SyncWindow(window);
        choose("Window size", ">");
        SDL_SyncWindow(window);
        int width = 0;
        int height = 0;
        SDL_GetWindowSize(window, &width, &height);
        check(width == now.window_width && height == now.window_height && width > 800, "the window takes the next size");
        choose("Window size", "<");
        choose("Window size", ">");
        check(width == now.window_width && height == now.window_height, "smaller, then larger, is the same size again");

        testBugs(launcher, window, savePage);
        testHints(launcher, window);
        testHighlights(launcher, window, savePage);

        mouseTo(launcher, window, menu.tabRect(TAB_AUDIO), 0.5f, SDL_BUTTON_LEFT);
        const SDL_FRect value = menu.volumeRect(menu.findRow("Master volume"));
        const auto volumeAt = [&](int bars) { return (bars + 0.5f) / (VOLUME_MAX + 1); };
        mouseTo(launcher, window, value, volumeAt(4), SDL_BUTTON_LEFT);
        check(now.volume == 4, "clicking the volume bar sets it");
        mouseTo(launcher, window, value, 0.01f, SDL_BUTTON_LEFT);
        pressKey(launcher, SDLK_LEFT);
        check(now.volume == 0, "volume stops at silent");
        for (int i = 0; i < 7; i++) {
            pressKey(launcher, SDLK_RIGHT, i > 0);
        }
        check(now.volume == 7, "holding right raises the volume");
        for (const auto& [label, setting] : {std::pair("In game", &Settings::music_volume_race), std::pair("Elsewhere", &Settings::music_volume_menu)}) {
            mouseTo(launcher, window, menu.volumeRect(menu.findRow(label)), volumeAt(3), SDL_BUTTON_LEFT);
            pressKey(launcher, SDLK_RIGHT);
            check(now.*setting == 4 && now.volume == 7, "the music has two bars of its own");
        }
        choose("Play on", ">");
        check(!now.speakers.empty(), "the device can be chosen");
        choose("Speakers", "Headphones 3D");
        check(now.speaker_setup == static_cast<int>(SpeakerSetup::HEADPHONES), "and what stands there");
        check(now.other_engines, "the others' engines are heard from the start");
        choose("Other bikes' engines", "Off");
        check(!now.other_engines, "and can be switched off, as in the original");
        choose("Varied sounds", "Off");
        check(!now.vary_sounds, "the original's way to pick sounds can be chosen");
        choose("Sound in background", "Off");
        check(!now.background_sound, "sound in background turns off");
        savePage("tab_audio");

        check(menu.isOpen() && now.controls == Controls(), "nobody has changed the controls yet");
        launcher.settings().controls = n64Controls();
        testControls(launcher, window, savePage);
        expected = now;
    }
    check(loadSettings(settings) == expected, "every setting is remembered");
    {
        Launcher launcher(window, renderer, settings, art);
        SettingsMenu& menu = launcher.settingsMenu();
        mouseToRow(launcher, window, MAIN_SETTINGS, SDL_BUTTON_LEFT);
        for (int player = 0; player < MAX_SCREEN_PLAYERS; player++) {
            openPlayer(launcher, window, player);
            menu.scrollTo(menu.findRow("Reset to defaults"));
            mouseTo(launcher, window, menu.rowRect(menu.findRow("Reset to defaults")), 0.2f, SDL_BUTTON_LEFT);
        }
        check(launcher.settings().controls == Controls(), "Reset to defaults resets the controls of each player");
        mouseTo(launcher, window, menu.tabRect(TAB_GAMEPLAY), 0.5f, SDL_BUTTON_LEFT);
        clickChoice(launcher, window, "Open launcher at start", "Off");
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
            text += letter == '"' || letter == '\\' ? "\\" : "";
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
    static const std::set<std::string> SAME = {"Open", "Road", "64", "N64", "Open Road 64", "LB", "RB", "English", ""};
    const std::string whole = text.ends_with("...") ? text.substr(0, text.size() - 3) : text;
    if (whole.size() > 4 && speakers.find(whole) != std::string::npos) {
        return true;  // the system's own name for them, in two lines or cut to fit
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
    const ShownText* before = nullptr;
    for (const ShownText& drawn : s_drawn) {
        const SDL_FRect& place = drawn.place;
        const ShownText* const last = std::exchange(before, &drawn);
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
        for (const ShownText& other : s_drawn) {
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
        lookAtTexts(launcher, english, too_long);
        if (tab == TAB_CONTROLS) {
            openPlayer(launcher, window, MAX_SCREEN_PLAYERS - 1);
            lookAtTexts(launcher, english, too_long);
            openPlayer(launcher, window, 0);
        } else {
            pressKey(launcher, SDLK_RIGHT);  // from the section under the mouse to its rows
        }
        pressKey(launcher, SDLK_UP);
        lookAtTexts(launcher, english, too_long);
        pressKey(launcher, SDLK_RIGHT);
        if (tab == TAB_CONTROLS) {
            pressKey(launcher, SDLK_DOWN);  // from his tab
        }
        const int first = menu.selectedRow();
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
                pressKey(launcher, SDLK_LEFT);
            } else if (row.label == langText("settings.controls.reset")) {
                pressKey(launcher, SDLK_RETURN);
                lookAtTexts(launcher, english, too_long);
            }
            pressKey(launcher, SDLK_DOWN);
            if (menu.selectedRow() == first) {
                break;
            }
        }
    }
}

// The names of the tabs, which are longer in some languages, keep clear of each other.
void checkTabNames(Launcher& launcher) {
    std::vector<SDL_FRect> names;
    s_drawn.clear();
    launcher.draw(1.0f);
    for (const char* const key : {"gameplay", "graphics", "controls", "bugs", "audio", "mods", "about"}) {
        const auto found = std::ranges::find(s_drawn, langText(std::string("settings.tabs.") + key), &ShownText::text);
        names.push_back(found != s_drawn.end() ? found->place : SDL_FRect{});
    }
    bool apart = names[0].w > 0.0f;
    for (size_t i = 0; i < names.size(); i++) {
        const SDL_FRect tab = launcher.settingsMenu().tabRect(static_cast<int>(i));
        apart = apart && names[i].x + names[i].w <= tab.x + tab.w - 12.0f && (i == 0 || names[i].y - (names[i - 1].y + names[i - 1].h) >= 12.0f);
    }
    check(apart, "the names of the tabs are well apart, and within their signs");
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
        const auto found = std::ranges::find(s_drawn, version, &ShownText::text);
        return found != s_drawn.end() ? found->place : SDL_FRect{};
    };
    watchDrawnText(onDrawnText);
    const SDL_FRect corner = placeOfVersion();
    check(corner.x > 1000 && corner.x + corner.w < 1440 && corner.y > 1000 && corner.y + corner.h < 1080,
          "the version is in the bottom right corner");
    launcher.showMessage(langText("render.no_vulkan", {{"reason", "VK_ERROR_INCOMPATIBLE_DRIVER"}}));
    placeOfVersion();
    check(std::ranges::none_of(s_drawn, [&](const ShownText& other) {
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
        for (const ShownText& a : s_drawn) {
            for (const ShownText& b : s_drawn) {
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
        look();
        if (tab == TAB_CONTROLS) {
            for (int players = 1; players <= MAX_SCREEN_PLAYERS; players++) {
                openPlayer(launcher, window, players - 1);
                look();
            }
            openPlayer(launcher, window, 1);
        }
        pressKey(launcher, SDLK_UP);
        look();
        pressKey(launcher, SDLK_RIGHT);
        if (tab == TAB_CONTROLS) {
            look();
            pressKey(launcher, SDLK_DOWN);  // from the player's tab
        }
        const int first = menu.selectedRow();
        for (int last = -1; menu.selectedRow() > last; pressKey(launcher, SDLK_DOWN)) {
            last = menu.selectedRow();
            look();
        }
        check(menu.selectedRow() == first, "down from the last row is the first");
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
        clickChoice(launcher, window, "Language", "[EEngliish]");
        check(currentLanguage() == "test" && menu.row(row).label == "[Laanguuaagee]", "it changes the words at once");
        check(loadSettings(settings).language == "test", "it is saved by its code");
        clickChoice(launcher, window, "[Laanguuaagee]", "English");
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
        openPlayer(launcher, window, 1);
        savePicture(launcher, window, renderer, 1024, 768, folder + "/language_player.png");
        watchDrawnText(nullptr);
        // Mods have the names that their makers gave them, and so have other games.
        std::erase_if(untranslated, [&launcher](const std::string& text) {
            return std::ranges::any_of(allImporters(), [&text](const Importer& importer) { return std::string(importer.name).find(text) != std::string::npos; }) ||
                   std::ranges::any_of(launcher.ui().allMods(), [&text](const Mod& mod) { return mod.name.find(text) != std::string::npos; });
        });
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
    std::string shown;  // it can go on in the next line
    for (const ShownText& drawn : s_drawn) {
        shown += drawn.text + " ";
    }
    const bool told = shown.find(langText("settings.not_saved")) != std::string::npos;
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
    for (int i = SDL_SCANCODE_UNKNOWN + 1; i < SDL_SCANCODE_COUNT; i++) {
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

#if OR64_DEV_TOOLS
enum { START, ROM, SETTINGS, VIEWER, DISCORD, EXIT };
#else
enum { START, ROM, SETTINGS, DISCORD, EXIT };
#endif

// The pages on the web. Nothing opens a browser here.
void testPages(Launcher& launcher, SDL_Window* window, SDL_Renderer* renderer, const std::string& folder) {
    std::vector<std::string> opened;
    bool has_browser = true;
    launcher.settingsMenu().setOpenPage([&](const char* address) {
        opened.push_back(address);
        return has_browser;
    });
    mouseToRow(launcher, window, DISCORD, SDL_BUTTON_LEFT);
    check(opened == std::vector<std::string>{DISCORD_INVITE} && launcher.message().empty(), "Discord opens the invitation");
    launcher.setNewerVersion("0.2");
    savePicture(launcher, window, renderer, 1024, 768, folder + "/update_4x3.png");
    savePicture(launcher, window, renderer, 1920, 1080, folder + "/update_16x9.png");
    mouseToRow(launcher, window, EXIT, 0);  // where a newer version is now, with Exit below it
    pressGamepad(launcher, SDL_GAMEPAD_BUTTON_SOUTH);
    check(opened.size() == 2 && opened.back() == RELEASES_PAGE && launcher.result() == LauncherResult::OPEN, "a newer version has a row that opens its page");
    has_browser = false;
    pressKey(launcher, SDLK_RETURN);
    check(launcher.message().find(RELEASES_PAGE) != std::string::npos, "without a browser the address is there to read");
    launcher.setNewerVersion("");
    has_browser = true;
    pressKey(launcher, SDLK_F1);
    SettingsMenu& menu = launcher.settingsMenu();
    mouseTo(launcher, window, menu.rowRect(menu.findRow("Discord")), 0.2f, SDL_BUTTON_LEFT);
    check(opened.size() == 4 && opened.back() == DISCORD_INVITE, "the settings have the invitation too");
    const bool was_on = launcher.settings().check_updates;
    clickChoice(launcher, window, "Check for updates", "Off");
    const bool is_off = !launcher.settings().check_updates;
    clickChoice(launcher, window, "Check for updates", "On");
    check(was_on && is_off && launcher.settings().check_updates, "and a switch for looking for updates");
    pressKey(launcher, SDLK_F1);
    launcher.settingsMenu().setOpenPage([](const char*) { return false; });
}

void testFirstScreen(SDL_Window* window, SDL_Renderer* renderer, const std::string& rom, const std::string& settings, const std::string& folder) {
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

        testPages(launcher, window, renderer, folder);
        mouseToRow(launcher, window, START, 0);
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
        launcher.ui().scripts().open("base:main");  // past the title
        const std::string page = launcher.racePage().openId();
        for (const bool with_key : {true, false}) {
            const auto press = [&] { with_key ? pressKey(launcher, SDLK_F1) : pressGamepad(launcher, SETTINGS_BUTTON); };
            press();
            const bool was_open = launcher.settingsMenu().isOpen();
            pressKey(launcher, SDLK_F1, true);
            press();
            check(was_open && !launcher.settingsMenu().isOpen() && launcher.racePage().openId() == page, with_key ? "F1 opens the settings over the game's menus and closes them" : "so does Back");
        }
        testRacePage(launcher, window, renderer, folder);
        testGuide(launcher);
        testOldControls(folder);
        testPlayersAgree(launcher, window, settings);
#if OR64_DEV_TOOLS
        mouseToRow(launcher, window, VIEWER, SDL_BUTTON_LEFT);
        check(launcher.result() == LauncherResult::OPEN_VIEWER, "clicking Viewer opens it");
        launcher.reopen();
        launcher.showMessage(langText("render.no_vulkan", {{"reason", "VK_ERROR_INCOMPATIBLE_DRIVER"}}));
        savePicture(launcher, window, renderer, 1024, 768, folder + "/long_message_4x3.png");
#endif
        mouseToRow(launcher, window, 0, SDL_BUTTON_LEFT);
        launcher.ui().scripts().open("base:main");
        savePicture(launcher, window, renderer, 1280, 720, folder + "/main_menu.png");
        clickRow(launcher, window, "main.quit", 0.1f);
        check(launcher.result() == LauncherResult::EXIT, "Quit in the main menu ends the program");
        launcher.reopen();
        while (launcher.racePage().isOpen()) {
            pressKey(launcher, SDLK_ESCAPE);
        }
        mouseToRow(launcher, window, EXIT, 0);
        pressGamepad(launcher, SDL_GAMEPAD_BUTTON_SOUTH);
        check(launcher.result() == LauncherResult::EXIT, "gamepad A on Exit leaves");
    }
}

// The parts need nothing of each other, so they can run at the same time, each with a folder of its own.
// Only the second one uses the network, whose port is always the same.
constexpr int PART_COUNT = 4;

void run(SDL_Window* window, SDL_Renderer* renderer, const std::string& rom, const std::string& folder, const char* art, int part) {
    const std::string settings = folder + "/settings.txt";
    SDL_RemovePath(settings.c_str());
    if (part == 1) {
        testFirstScreen(window, renderer, rom, settings, folder);
        SDL_RemovePath(settings.c_str());
        return;
    }
    dropFile(*std::make_unique<Launcher>(window, renderer, settings, folder + "/no_art"), rom);
    if (part == 2) {
        Launcher launcher(window, renderer, settings, folder + "/no_art");
        testOnlinePage(launcher, window, renderer, folder);
        testTwoPrograms(folder);
    } else if (part == 3) {
        testPlayersRemembered(window, renderer, rom, folder);
        testRomBesideGame(window, renderer, rom, folder);
        testSettings(window, renderer, settings, folder, art != nullptr ? art : folder + "/no_art");
        testOwnArt(window, renderer, settings, folder);
        testScriptMenu(window, renderer, folder);
        testLettering();
        testUnsavedSettings(window, renderer, folder);
        testVersion(window, renderer, settings, folder);
    } else {
        testOverlaps(window, renderer, settings, folder);
        testLanguages(window, renderer, settings, folder);
        if (art != nullptr) {
            testScene(window, renderer, settings, folder, art);
        }
    }
    SDL_RemovePath(settings.c_str());
}

}  // namespace

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);  // so that a crash hides nothing
    int only_part = 0;
    if (const std::string_view last = argv[argc - 1]; last.starts_with("part=")) {
        only_part = std::atoi(last.data() + 5);
        argc--;
    }
    if ((argc != 3 && argc != 4) || only_part < 0 || only_part > PART_COUNT) {
        std::printf("usage: launcher_test <your ROM> <empty folder> [art folder] [part=1 to part=%d]\n", PART_COUNT);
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
        // "(5 more times) ..." comes when its time is up, so it can belong to any earlier check.
        if (record.level >= LOG_LEVEL_WARNING && record.message.find(" more times) ") == std::string::npos) {
            s_warnings.emplace_back(record.message);
        }
    });
    check(loadLanguages(LANG_FOLDER).empty(), "the shipped languages load");
    for (int part = 1; part <= PART_COUNT; part++) {
        if (only_part == 0 || part == only_part) {
            run(window, renderer, argv[1], argv[2], argc == 4 ? argv[3] : nullptr, part);
        }
    }
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    std::printf("%d failed\n", s_failures);
    return s_failures == 0 ? 0 : 1;
}
