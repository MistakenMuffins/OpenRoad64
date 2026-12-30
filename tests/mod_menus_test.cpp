// The sections "Mods" and "Importers" of the settings, by keys, mouse and gamepad, with pictures of its pages. It needs no ROM and shows no window.
//
//   mod_menus_test <folder for pictures and test files> [the game of the first importer, for its test]
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "check_test.hpp"
#include "core/lang.hpp"
#include "menu/game_ui.hpp"
#include "menu/settings_menu.hpp"
#include "program/languages.hpp"

namespace fs = std::filesystem;

namespace {

void check(bool is_right, const std::string& what) { expect(is_right, what.c_str()); }

void writeFile(const fs::path& path, const std::string& text) {
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary) << text;
}

void writeMods(const fs::path& mods) {
    writeFile(mods / "base/mod.json", R"({ "id": "base", "version": 1, "name": "Open Road 64" })");
    writeFile(mods / "horns/mod.json", R"({ "id": "horns", "version": 3, "name": "Loud Horns", "needs": ["base", "sounds"],
        "options": [
            { "id": "loud", "kind": "switch", "label_key": "horns.loud", "help_key": "horns.loud.help", "default": true },
            { "id": "tune", "kind": "choice", "label_key": "horns.tune", "default": "low",
              "choices": [{ "value": "low", "label_key": "horns.low" }, { "value": "high", "label_key": "horns.high" }] },
            { "id": "range", "kind": "number", "label_key": "horns.range", "default": 50, "min": 10, "max": 100, "step": 5 },
            { "id": "word", "kind": "text", "label_key": "horns.word", "default": "Honk", "only_for_player": true }],
        "inputs": [{ "id": "horn", "label_key": "horns.horn", "key": "H", "gamepad": "dpup" }, { "id": "wave", "label_key": "horns.wave", "key": "W" }] })");
    writeFile(mods / "horns/lang/en.json", R"({ "horns.loud": "Very loud", "horns.loud.help": "Heard from far away.", "horns.tune": "Tune", "horns.low": "Low", "horns.high": "High",
        "horns.range": "Range", "horns.word": "Word", "horns.horn": "Horn", "horns.wave": "Wave" })");
    writeFile(mods / "sounds/mod.json", R"({ "id": "sounds", "version": 1, "name": "More Sounds" })");
    writeFile(mods / "night/mod.json", R"({ "id": "night", "version": 12, "name": "Night Sky", "kind": "visual" })");
    writeFile(mods / "lonely/mod.json", R"({ "id": "lonely", "version": 1, "name": "Lonely", "needs": ["nobody"] })");
    writeFile(mods / "broken/mod.json", "{ oops");
}

class Hands {
public:
    Hands(SDL_Window* window, SDL_Renderer* renderer, fs::path folder)
        : m_folder(std::move(folder)), m_window(window), m_renderer(renderer), m_place(window, renderer), settings(loadSettings((m_folder / "settings.txt").string())), ui(settings, m_folder),
          menu(m_place, settings, (m_folder / "settings.txt").string(), choices) {
        choices.player_count = 2;
        menu.setMods(ui);
        menu.setImporters(ui);
        menu.open(KEYS_AND_MOUSE);
        click(menu.tabRect(TAB_MODS));
        key(SDLK_RIGHT);
    }

    void key(SDL_Keycode code) {
        SDL_Event event = {};
        event.type = SDL_EVENT_KEY_DOWN;
        event.key.key = code;
        event.key.scancode = SDL_GetScancodeFromKey(code, nullptr);
        menu.handleEvent(event);
    }
    void pad(SDL_GamepadButton button) {
        SDL_Event event = {};
        event.type = SDL_EVENT_GAMEPAD_BUTTON_DOWN;
        event.gbutton.which = 1;
        event.gbutton.button = static_cast<Uint8>(button);
        menu.handleEvent(event);
    }
    void click(const SDL_FRect& rect, Uint8 button = SDL_BUTTON_LEFT) {
        int height = 0;
        SDL_GetWindowSize(m_window, nullptr, &height);
        SDL_Event event = {};
        event.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
        event.button.button = button;
        event.button.x = (rect.x + rect.w / 2) * static_cast<float>(height) / 1080;
        event.button.y = (rect.y + rect.h / 2) * static_cast<float>(height) / 1080;
        menu.handleEvent(event);
    }
    // Goes there with the arrows.
    void select(const std::string& label) {
        const int row = menu.findRow(label);
        check(row >= 0, "there is a row " + label);
        for (int i = 0; i < 50 && row >= 0 && menu.selectedRow() != row; i++) {
            key(SDLK_DOWN);
        }
    }
    void choose(const std::string& label) {
        select(label);
        key(SDLK_RETURN);
    }
    std::string value(const std::string& label) {
        const int row = menu.findRow(label);
        return row >= 0 ? menu.row(row).value : "";
    }
    void picture(const std::string& name) {
        for (const SDL_Point size : {SDL_Point{1920, 1080}, {1024, 768}}) {
            SDL_SetWindowSize(m_window, size.x, size.y);
            SDL_SyncWindow(m_window);
            SDL_SetRenderDrawColor(m_renderer, 40, 30, 50, 255);
            SDL_RenderClear(m_renderer);
            ScreenPainter painter(m_renderer, static_cast<float>(size.y) / 1080);
            menu.draw(painter);
            SDL_Surface* const surface = SDL_RenderReadPixels(m_renderer, nullptr);
            SDL_SavePNG(surface, (m_folder / (name + "_" + std::to_string(size.x) + ".png")).string().c_str());
            SDL_DestroySurface(surface);
        }
    }
private:
    fs::path m_folder;
    SDL_Window* m_window;
    SDL_Renderer* m_renderer;
    WindowPlace m_place;

public:
    Settings settings;
    RaceChoices choices;
    GameUi ui;
    SettingsMenu menu;
};

std::string idsOfOwn(const GameUi& ui) {
    std::string text;
    for (const std::string& id : idsOf(ui.ownMods())) {
        text += (text.empty() ? "" : " ") + id;
    }
    return text;
}

void testList(Hands& hands) {
    std::puts("The list:");
    check(hands.ui.allMods().size() == 5 && idsOfOwn(hands.ui) == "base night sounds horns", "all are there, and those that can be used are on: " + idsOfOwn(hands.ui));
    check(hands.menu.findRow("Loud Horns") >= 0 && hands.menu.findRow("Night Sky") >= 0 && hands.menu.row(hands.menu.findRow("Lonely")).note == langText("settings.mods.broken"), "with their names, and one with a problem");
    check(hands.menu.row(hands.menu.findRow("Lonely")).help.find("needs nobody") != std::string::npos, "and what it is");
    check(hands.menu.findRow("broken") >= 0 && hands.menu.findRow(langText("settings.mods.problems")) >= 0, "and a broken one below");
    hands.picture("mod_list");
    const auto clickSwitch = [&](const char* name, std::size_t button) {
        const int row = hands.menu.findRow(name);
        hands.click(hands.menu.choiceRectsOf(hands.menu.row(row), row)[button]);
    };
    clickSwitch("Night Sky", 0);
    check(!hands.settings.mods.isOn("night") && hands.menu.findRow("Night Sky") >= 0, "a click on Off switches a mod off, right in the list");
    clickSwitch("Night Sky", 0);
    check(!hands.settings.mods.isOn("night"), "once more changes nothing");
    clickSwitch("Night Sky", 1);
    check(hands.settings.mods.isOn("night"), "and On switches it on");
    hands.key(SDLK_LEFT);
    check(!hands.settings.mods.isOn("night"), "so do the keys");
    hands.key(SDLK_RIGHT);
    SDL_FRect name = hands.menu.rowRect(hands.menu.findRow("Loud Horns"));
    name.w /= 4;
    hands.click(name);
    check(hands.menu.findRow(langText("settings.mods.use")) == hands.menu.selectedRow(), "a click on its name opens its page");
    hands.picture("mod");
    check(hands.menu.findRow("Very loud") >= 0 && hands.menu.findRow("Horn") >= 0, "with its options and controls");
    hands.select(langText("settings.mods.order"));
    hands.key(SDLK_LEFT);
    check(idsOf(hands.ui.allMods())[2] == "sounds" && idsOf(hands.ui.allMods())[3] == "horns", "it can't be loaded before what it needs");
    hands.key(SDLK_ESCAPE);
    hands.choose("More Sounds");
    hands.select(langText("settings.mods.order"));
    hands.key(SDLK_RIGHT);
    hands.key(SDLK_LEFT);
    check(idsOf(hands.ui.allMods())[1] == "sounds" && idsOf(hands.ui.allMods())[2] == "night", "another one can be moved");
    hands.click(hands.menu.backRect());
    check(hands.menu.findRow("Night Sky") == hands.menu.selectedRow() + 1, "back to the list, on the same mod");
    hands.choose("Night Sky");
    hands.key(SDLK_LEFT);
    hands.key(SDLK_ESCAPE);
    check(hands.value("Night Sky") == langText("settings.off"), "one is off");
    hands.choose("Loud Horns");
    hands.choose(langText("settings.mods.pack"));
}

void testOptions(Hands& hands) {
    std::puts("Options:");
    hands.select("Very loud");
    hands.key(SDLK_RETURN);
    hands.select("Tune");
    hands.key(SDLK_RIGHT);
    hands.select("Range");
    hands.key(SDLK_RIGHT);
    hands.key(SDLK_RIGHT);
    hands.click(hands.menu.choiceRectsOf(hands.menu.row(hands.menu.selectedRow()), hands.menu.selectedRow())[0]);
    hands.choose("Word");
    for (const char* text : {" a", "loud one that is longer than a name"}) {
        SDL_Event event = {};
        event.type = SDL_EVENT_TEXT_INPUT;
        event.text.text = text;
        hands.menu.handleEvent(event);
    }
    hands.key(SDLK_RETURN);
    const auto& chosen = hands.settings.mods.options;
    check(chosen.at("horns:loud") == "off" && chosen.at("horns:tune") == "high" && chosen.at("horns:range") == "55" && chosen.at("horns:word") == "Honk aloud one that is longer than a name", "all kinds can be changed");
    hands.picture("mod_options");
}

void testButtons(Hands& hands) {
    std::puts("Buttons:");
    check(hands.value("Horn") == "H" && !hands.menu.row(hands.menu.findRow("Horn")).right.empty(), "what the mod suggests");
    check(hands.menu.row(hands.menu.findRow("Wave")).help.find(langText("settings.mods.buttons.twice", {{"others", ""}})) != std::string::npos, "W is used twice, and it says so");
    hands.choose("Horn");
    hands.key(SDLK_F1);
    check(hands.menu.isListening(), "F1 is for the settings");
    hands.key(SDLK_1);
    check(hands.value("Horn") == "1" && hands.menu.row(hands.menu.findRow("Horn")).help.find(langText("settings.mods.buttons.twice", {{"others", ""}})) == std::string::npos,
          "1 is the N64's D-pad, which does nothing in a race");
    hands.choose("Horn");
    hands.key(SDLK_J);
    check(!hands.menu.isListening() && hands.value("Horn") == "J", "another key");
    hands.click(hands.menu.controlRect(hands.menu.findRow("Horn"), 1));
    hands.pad(SDL_GAMEPAD_BUTTON_RIGHT_STICK);
    check(hands.settings.mods.buttons[0].at("horns:horn").pad.button == SDL_GAMEPAD_BUTTON_RIGHT_STICK, "another button");
    hands.picture("mod_controls");
    const SDL_FRect back = hands.menu.backRect(), last = hands.menu.rowRect(hands.menu.selectedRow());
    check(last.y + last.h <= back.y, "the way back stays below the rows, however far they are scrolled");
    hands.select(langText("settings.mods.player"));
    hands.key(SDLK_RIGHT);
    check(hands.value("Horn") != "J" && hands.value("Horn") != "H", "the second player has his own, and no key at first");
    hands.click(hands.menu.controlRect(hands.menu.findRow("Horn"), 0));
    hands.key(SDLK_G);
    check(hands.settings.mods.buttons[1].at("horns:horn").key == SDL_SCANCODE_G, "which he can choose");
}

}  // namespace

// `game`: a copy of the first importer's game, or empty. Its row is never chosen before, as that opens the system's own window.
void testImporters(Hands& hands, const fs::path& folder, const std::string& game) {
    std::puts("The importers:");
    const Importer& importer = allImporters().front();
    const std::string name = importer.name;
    hands.key(SDLK_ESCAPE);
    hands.click(hands.menu.tabRect(TAB_IMPORTERS));
    hands.key(SDLK_RIGHT);
    const auto row = [&] { return hands.menu.row(hands.menu.findRow(name)); };
    const auto wait = [&] {
        std::string seen;
        for (int i = 0; i < 3000 && (row().value.empty() || row().value.ends_with("%")); i++) {
            if (row().value != seen && !row().value.empty()) {
                seen = row().value;
            }
            if (row().help.starts_with(langText("import.not_the_game")) || row().help.starts_with(langText("import.cancelled"))) {
                break;
            }
            SDL_Delay(10);
            hands.menu.update();
        }
        return seen;
    };
    check(hands.menu.tab() == TAB_IMPORTERS && hands.menu.selectedRow() == hands.menu.findRow(name) && row().kind == RowKind::ACTION && row().value.empty(), "there is one for " + name);
    hands.picture("importers");
    writeFile(folder / "wrong.iso", std::string(5000, 'x'));
    hands.menu.importPages().start(importer, (folder / "wrong.iso").string());
    check(row().value.ends_with("%"), "it shows how far it is");
    wait();
    check(row().help.starts_with(langText("import.not_the_game")) && !fs::exists(folder / "mods" / importer.mods[0]), "another file isn't taken");
    hands.picture("importers_wrong");
    if (!game.empty()) {
        hands.menu.importPages().start(importer, game);
        hands.key(SDLK_RETURN);
        wait();
        check(row().help.starts_with(langText("import.cancelled")) && !fs::exists(folder / "mods" / importer.mods[0]), "choosing it again stops it");
        const std::size_t before = hands.ui.allMods().size();
        hands.menu.importPages().start(importer, game);
        const std::string seen = wait();
        check(row().value == langText("import.is_there") && row().help.starts_with(langText("import.done")), "then it is there, last seen at " + seen);
        check(hands.ui.allMods().size() == before + importer.mods.size() && idsOfOwn(hands.ui).find(importer.mods[0]) != std::string::npos, "its mods are used at once: " + idsOfOwn(hands.ui));
        hands.picture("importers_done");
        hands.click(hands.menu.tabRect(TAB_MODS));
        hands.key(SDLK_RIGHT);
        hands.choose(name);
        check(hands.menu.findRow(langText("settings.mods.pack")) < 0, "what stays on this PC can't be packed for others");
        hands.picture("importers_mod");
    }
}

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc < 2) {
        std::printf("usage: mod_menus_test <folder> [GAME TO IMPORT]\n");
        return 2;
    }
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy");
    SDL_SetHint(SDL_HINT_RENDER_DRIVER, "software");
    SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy");
    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;
    if (!SDL_Init(SDL_INIT_VIDEO) || !SDL_CreateWindowAndRenderer("test", 1280, 720, 0, &window, &renderer)) {
        std::printf("no SDL: %s\n", SDL_GetError());
        return 1;
    }
    check(loadLanguages(LANG_FOLDER).empty(), "the shipped languages load");
    const fs::path folder = fs::path(argv[1]) / "mod_menus";
    std::error_code error;
    fs::remove_all(folder, error);
    writeMods(folder / "mods");
    {
        Hands hands(window, renderer, folder);
        testList(hands);
        testOptions(hands);
        testButtons(hands);
        hands.menu.close();
        check(idsOfOwn(hands.ui) == "base sounds horns", "closing the settings uses them: " + idsOfOwn(hands.ui));
        check(fs::exists(folder / "packed_mods/horns.or64mod"), "a mod was packed");
    }
    {
        Hands again(window, renderer, folder);
        check(idsOfOwn(again.ui) == "base sounds horns" && again.settings.mods.options.at("horns:range") == "55" && again.settings.mods.buttons[0].at("horns:horn").key == SDL_SCANCODE_J &&
                  again.settings.mods.order.size() == 5, "all of it is remembered");
        again.menu.close();
        again.menu.open(KEYS_AND_MOUSE, true);
        again.click(again.menu.tabRect(TAB_MODS));
        again.key(SDLK_RIGHT);
        again.choose("Loud Horns");
        check(again.menu.row(again.menu.findRow(langText("settings.mods.use"))).kind == RowKind::UNUSABLE, "during a race no mod is switched off");
    }
    {
        Hands hands(window, renderer, folder);
        testImporters(hands, folder, argc > 2 ? argv[2] : "");
    }
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return finishTest("mod_menus_test");
}
