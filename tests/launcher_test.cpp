// Runs the launcher without a visible window: sends it input, checks what it
// does, and saves pictures of it at several window shapes.
//
//   launcher_test <your ROM> <empty folder for pictures and test files> [art folder]

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <set>
#include <string>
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

void testSettings(SDL_Window* window, SDL_Renderer* renderer, const std::string& settings,
                  const std::string& folder, const std::string& art) {
    constexpr int MAIN_SETTINGS = 2;
    enum { KEYBOARD, GAMEPAD };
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
        check(menu.tab() == TAB_MODS, "the left shoulder button goes back a tab, round the end");
        savePage("tab_mods");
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
        mouseTo(launcher, window, menu.controlRect(N64_A, KEYBOARD), 0.5f, SDL_BUTTON_LEFT);
        check(menu.listening() && menu.selectedRow() == N64_A, "clicking a key waits for a new one");
        savePage("tab_controls");
        pressKey(launcher, SDLK_ESCAPE);
        check(!menu.listening() && menu.isOpen() && now.controls == Controls(), "Escape cancels it");
        pressKey(launcher, SDLK_RETURN);
        pressKey(launcher, SDLK_RETURN, true);
        check(menu.listening(), "still holding Enter isn't the new key");
        pressKey(launcher, SDLK_C);
        const Controls& controls = now.controls;
        check(!menu.listening() && controls.keys[N64_A] == SDL_SCANCODE_C && controls.keys[N64_B] == SDL_SCANCODE_X,
              "a key in use trades places");
        pressKey(launcher, SDLK_RETURN);
        pressKey(launcher, SDLK_LEFTBRACKET);
        check(controls.keys[N64_A] == SDL_SCANCODE_LEFTBRACKET, "a free key is taken");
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
        check(launcher.result() == LauncherResult::START_GAME, "with the launcher off, the game starts right away");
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
    static const std::set<std::string> SAME = {"Open", "Road", "64", "N64", ""};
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
    for (const DrawnText& drawn : s_drawn) {
        const SDL_FRect& place = drawn.place;
        if (!drawn.text.starts_with('[') && !isLanguageFree(drawn.text, launcher.settings().speakers)) {
            english.insert(drawn.text);
        }
        if (drawn.text.starts_with('[') && !drawn.text.ends_with(']')) {
            too_long.insert("cut off: " + drawn.text);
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
            const SettingsRow row = menu.row(menu.selectedRow());
            if (row.kind == RowKind::CHOICE && row.label != langText("settings.gameplay.language")) {
                for (int i = 0; i < 12; i++) {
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
        }
    }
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
        lookAtTexts(launcher, untranslated, too_long);
        dropFile(launcher, settings + ".missing");
        lookAtTexts(launcher, untranslated, too_long);
        dropFile(launcher, settings);
        lookAtTexts(launcher, untranslated, too_long);
        savePicture(launcher, window, renderer, 1024, 768, folder + "/language_menu.png");
        mouseToRow(launcher, window, 2, SDL_BUTTON_LEFT);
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
        check(launcher.result() == LauncherResult::START_GAME, "clicking Start game starts it");
        launcher.reopen();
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
