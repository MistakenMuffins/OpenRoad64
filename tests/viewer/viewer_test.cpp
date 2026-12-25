// Runs the whole viewer in real windows and drives it like a user, with SDL's events. Start it only on
// a desktop that nobody looks at. The pictures show the original's art, so they stay on your own PC.
//
//     viewer_test ROM FOLDER [TIMES]      FOLDER gets the output, pictures, and a copy of the sources to change names in
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <set>

#include "../render/render_test_tools.hpp"
#include "core/lang.hpp"
#include "debug/crash.hpp"
#include "debug/watchdog.hpp"
#include "program/languages.hpp"
#include "viewer/viewer.hpp"

namespace fs = std::filesystem;

namespace {

struct Size {
    int width, height;
};
constexpr Size PICTURE_SIZES[] = {{1280, 720}, {1920, 1080}, {1024, 768}, {3840, 2160}};

// The viewer with the user's hands.
class Hands {
public:
    Hands(Viewer& viewer, Drawing& drawing, std::string folder) : m_viewer(viewer), m_drawing(drawing), m_folder(std::move(folder)) {}

    ViewerWindow& window(std::size_t number = 0) { return *m_viewer.windows()[number]; }

    // Hands over all events and draws.
    void turn() {
        reportAlive();
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            m_viewer.handleEvent(event);
        }
        if (m_viewer.isOpen() && m_viewer.draw() == DrawResult::LOST) {
            expect(false, "the graphics card stopped");
        }
    }

    void key(SDL_Keycode code, SDL_Keymod mod = SDL_KMOD_NONE, std::size_t number = 0) {
        keyGoes(true, code, mod, number);
        keyGoes(false, code, mod, number);
        turn();
    }
    void keyGoes(bool down, SDL_Keycode code, SDL_Keymod mod = SDL_KMOD_NONE, std::size_t number = 0) {
        SDL_Event event = {};
        event.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
        event.key.windowID = id(number);
        event.key.key = code;
        event.key.scancode = SDL_GetScancodeFromKey(code, nullptr);
        event.key.mod = mod;
        event.key.down = down;
        SDL_PushEvent(&event);
    }
    void type(const char* text) {
        SDL_Event event = {};
        event.type = SDL_EVENT_TEXT_INPUT;
        event.text.windowID = id(0);
        event.text.text = text;
        SDL_PushEvent(&event);
        turn();
    }
    void button(SDL_GamepadButton button) {
        for (const bool down : {true, false}) {
            SDL_Event event = {};
            event.type = down ? SDL_EVENT_GAMEPAD_BUTTON_DOWN : SDL_EVENT_GAMEPAD_BUTTON_UP;
            event.gbutton.button = static_cast<Uint8>(button);
            SDL_PushEvent(&event);
        }
        turn();
    }
    void stick(SDL_GamepadAxis axis, Sint16 value) {
        SDL_Event event = {};
        event.type = SDL_EVENT_GAMEPAD_AXIS_MOTION;
        event.gaxis.axis = static_cast<Uint8>(axis);
        event.gaxis.value = value;
        SDL_PushEvent(&event);
        turn();
    }

    void point(SDL_FPoint place, std::size_t number = 0) {
        SDL_Event event = {};
        event.type = SDL_EVENT_MOUSE_MOTION;
        event.motion.windowID = id(number);
        toWindow(place, number, event.motion.x, event.motion.y);
        SDL_PushEvent(&event);
        turn();
    }
    void press(SDL_FPoint place, Uint8 button, bool down, std::size_t number = 0) {
        SDL_Event event = {};
        event.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
        event.button.windowID = id(number);
        event.button.button = button;
        toWindow(place, number, event.button.x, event.button.y);
        SDL_PushEvent(&event);
        turn();
    }
    void click(const SDL_FRect& rect, float across = 0.5f, Uint8 button = SDL_BUTTON_LEFT, std::size_t number = 0) {
        const SDL_FPoint place = {rect.x + rect.w * across, rect.y + rect.h / 2};
        press(place, button, true, number);
        if (number < m_viewer.windows().size()) {
            press(place, button, false, number);
        }
    }
    void clickRow(const char* label_key, float across = 0.8f, std::size_t number = 0) {
        const int row = window(number).findRow(langText(label_key));
        expect(row >= 0, label_key);
        click(ViewerWindow::rowRect(row), across, SDL_BUTTON_LEFT, number);
    }
    void wheel(SDL_FPoint place, float steps) {
        SDL_Event event = {};
        event.type = SDL_EVENT_MOUSE_WHEEL;
        event.wheel.windowID = id(0);
        event.wheel.y = steps;
        toWindow(place, 0, event.wheel.mouse_x, event.wheel.mouse_y);
        SDL_PushEvent(&event);
        turn();
    }

    // What the window shows, in all sizes.
    void picture(const std::string& name, std::size_t number = 0) {
        for (const Size& size : PICTURE_SIZES) {
            const ImageId image = m_drawing.renderer->addImage(size.width, size.height);
            Frame frame = window(number).frame(size.width, size.height);
            frame.image = image;
            expect(m_drawing.renderer->draw({&frame, 1}) == DrawResult::DRAWN, "a picture is drawn");
            savePicture(m_drawing.renderer->readImage(image), std::format("{}/{}_{}x{}.ppm", m_folder, name, size.width, size.height));
            m_drawing.renderer->remove(image);
        }
    }

private:
    SDL_WindowID id(std::size_t number) { return SDL_GetWindowID(window(number).sdlWindow()); }
    void toWindow(SDL_FPoint place, std::size_t number, float& x, float& y) {
        int width = 0;
        int height = 0;
        SDL_GetWindowSize(window(number).sdlWindow(), &width, &height);
        const float scale = static_cast<float>(height) / pageSize(width, height).y;
        x = place.x * scale;
        y = place.y * scale;
    }

    Viewer& m_viewer;
    Drawing& m_drawing;
    std::string m_folder;
};

std::string nameOf(const ModelPage& page) { return page.shown() != nullptr ? page.shown()->name : "nothing"; }

void testModels(Hands& hands) {
    ViewerWindow& window = hands.window();
    ModelPage& page = window.models();
    expect(window.page() == PAGE_MODELS && nameOf(page) == "MODEL_COW_BROWN", "it opens with the first model");

    // Every single one. The arrow keys start on the row with the kind.
    for (const AssetKind kind : {AssetKind::MODEL, AssetKind::TEXTURE, AssetKind::SPRITE, AssetKind::ANIM}) {
        while (window.findRow(langText("viewer.models.kind")) != 0 || page.shown()->kind != kind) {
            hands.clickRow("viewer.models.kind");
        }
        hands.clickRow("viewer.models.shown", 0.45f);  // the left arrow: round to the last one
        hands.clickRow("viewer.models.shown");
        const int count = page.shownCount();
        std::set<int> seen;
        for (int i = 0; i < count; i++) {
            seen.insert(page.shown()->number);
            hands.key(SDLK_RIGHT);
        }
        std::printf("      %d shown\n", count);
        expect(count > 100 && static_cast<int>(seen.size()) == count && page.shown()->number == *seen.begin(), "all of a kind, and round to the first");
    }
    hands.clickRow("viewer.models.kind");

    hands.key(SDLK_2);
    expect(window.typing() != nullptr && window.typing()->text() == "2", "a digit starts a number");
    hands.type("81");
    hands.key(SDLK_RETURN);
    expect(window.typing() == nullptr && nameOf(page) == "MODEL_BLIMP", "281 is the blimp");
    hands.point({400, 200});
    hands.picture("model_mouse");
    hands.key(SDLK_1);
    hands.type("9999");
    hands.key(SDLK_RETURN);
    expect(window.typing() != nullptr && !window.typing()->problem().empty(), "a number that isn't there");
    hands.picture("number_wrong");
    hands.key(SDLK_ESCAPE);
    expect(window.typing() == nullptr && nameOf(page) == "MODEL_BLIMP", "Escape leaves it");

    hands.key(SDLK_F3);
    hands.type("Rider sport");
    expect(nameOf(page).starts_with("MODEL_RIDER_SPORT") && page.shownCount() < 40, "the search shows what fits while typing");
    hands.picture("search_keyboard");
    hands.key(SDLK_RETURN);
    hands.clickRow("viewer.models.skin");
    hands.clickRow("viewer.models.detail");
    hands.wheel({400, 200}, 3);
    hands.picture("person");
    hands.press({400, 200}, SDL_BUTTON_LEFT, true);
    hands.point({450, 220});
    hands.press({450, 220}, SDL_BUTTON_LEFT, false);
    hands.press({400, 200}, SDL_BUTTON_MIDDLE, true);
    hands.point({430, 180});
    hands.press({430, 180}, SDL_BUTTON_MIDDLE, false);
    hands.picture("person_moved");

    // With the gamepad alone: search for DOG.
    hands.button(SDL_GAMEPAD_BUTTON_NORTH);
    for (int i = 0; i < 12; i++) {
        hands.button(SDL_GAMEPAD_BUTTON_WEST);
    }
    const auto choose = [&](int down, int across) {
        for (int i = 0; i < down; i++) hands.button(SDL_GAMEPAD_BUTTON_DPAD_DOWN);
        for (int i = 0; i < across; i++) hands.button(SDL_GAMEPAD_BUTTON_DPAD_RIGHT);
        hands.button(SDL_GAMEPAD_BUTTON_SOUTH);
    };
    choose(0, 3);   // D
    choose(1, 1);   // O, one row down and one on
    choose(4, 1);   // past the last row, where the keys are wider, and round to the first: G
    hands.picture("search_gamepad");
    expect(window.typing() != nullptr && window.typing()->text() == "DOG" && page.shownCount() == 5, "the letters on the screen");
    hands.button(SDL_GAMEPAD_BUTTON_START);
    expect(window.typing() == nullptr && page.shownCount() >= 2, "Start takes it");
    hands.click(ModelPage::listRect(1, ViewerWindow::rowRect(16).y));
    expect(nameOf(page) == "MODEL_DOG_2", "clicking a name in the list shows it");
    hands.key(SDLK_F3);
    for (int i = 0; i < 12; i++) hands.key(SDLK_BACKSPACE);
    hands.key(SDLK_RETURN);

    hands.clickRow("viewer.models.names");
    expect(page.shownCount() == 3 && page.shown()->mark != NameMark::SURE, "only the unsure ones");
    hands.clickRow("viewer.models.names");
    hands.clickRow("viewer.models.kind");
    hands.key(SDLK_PAGEDOWN);
    hands.picture("texture");
    hands.clickRow("viewer.models.kind");
    hands.key(SDLK_PAGEDOWN);
    hands.picture("sprite");
    hands.clickRow("viewer.models.kind");
    hands.clickRow("viewer.models.kind");
}

void testAnimations(Hands& hands) {
    ModelPage& page = hands.window().models();
    const RiderPreview& preview = page.preview();
    page.show(AssetKind::MODEL, MODEL_RIDER_CRUISER_MAN);
    expect(preview.animationOf(MODEL_RIDER_CRUISER_MAN) == RiderPreview::NO_ANIMATION, "a rider stands still at first");
    hands.clickRow("viewer.models.animation");
    expect(preview.animationOf(MODEL_RIDER_CRUISER_MAN) == ANIM_RIDER_CRUISER_LEAN, "the first animation for this body");
    expect(preview.animationOf(MODEL_RIDER_SPORT_MAN) == RiderPreview::NO_ANIMATION, "which isn't one for the other");
    SDL_Delay(60);
    hands.turn();
    hands.turn();
    expect(preview.seconds(ANIM_RIDER_CRUISER_LEAN) > 0, "it plays");
    hands.key(SDLK_SPACE);
    const float stopped = preview.seconds(ANIM_RIDER_CRUISER_LEAN);
    SDL_Delay(60);
    hands.turn();
    hands.turn();
    expect(!preview.plays && preview.seconds(ANIM_RIDER_CRUISER_LEAN) == stopped, "Space stops it");
    hands.key(SDLK_PERIOD);
    expect(preview.seconds(ANIM_RIDER_CRUISER_LEAN) != stopped, "the full stop goes on by one frame");
    hands.key(SDLK_COMMA);
    expect(std::abs(preview.seconds(ANIM_RIDER_CRUISER_LEAN) - stopped) < 1e-4f, "and the comma back");
    hands.clickRow("viewer.models.bike");
    expect(preview.bikeUnder(MODEL_RIDER_CRUISER_MAN) != nullptr && preview.bikeUnder(MODEL_PEDESTRIAN) == nullptr, "he sits on a bike");
    while (preview.bike() != MODEL_BIKE_RATTLER_600) hands.clickRow("viewer.models.bike");
    hands.picture("rider_on_bike");
    hands.clickRow("viewer.models.detail");
    hands.clickRow("viewer.models.detail");
    hands.picture("rider_on_bike_level_2");

    page.show(AssetKind::ANIM, ANIM_WEAPON_SPORT_CHAIN);
    for (int i = 0; i < 12; i++) hands.key(SDLK_PERIOD);
    hands.clickRow("viewer.models.animation.mirrored");
    hands.clickRow("viewer.models.animation.speed");
    while (preview.bike() != MODEL_BIKE_DUMOTO_500) hands.clickRow("viewer.models.bike");
    hands.picture("chain");
    hands.clickRow("viewer.models.animation.mirrored");
    while (preview.bike() != RiderPreview::NO_BIKE) hands.clickRow("viewer.models.bike", 0.45f);
    page.show(AssetKind::ANIM, ANIM_WEAPON_UNUSED_4);
    hands.picture("weapon_alone");
    page.show(AssetKind::ANIM, ANIM_PEDESTRIAN_WALK);
    hands.picture("pedestrian");
    page.show(AssetKind::MODEL, 0);
}

std::string readText(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}

void testNames(Hands& hands, const fs::path& sources) {
    ViewerWindow& window = hands.window();
    ModelPage& page = window.models();
    const fs::path list = sources / "src/assets/asset_names.inc";
    const fs::path test = sources / "tests/assets/asset_test.cpp";
    const std::string list_before = readText(list);
    const std::string test_before = readText(test);
    // In two parts: this file is in the copy as well, and a name that is used anywhere is refused.
    const std::string new_name = std::string("MODEL_ZEPPELIN") + "_9";
    page.show(AssetKind::MODEL, 281);
    hands.key(SDLK_F2);
    hands.type("!");
    for (int i = 0; i < 5; i++) hands.key(SDLK_BACKSPACE);
    hands.type("dog");
    expect(!window.typing()->problem().empty(), "MODEL_DOG is taken");
    hands.picture("rename_taken");
    hands.key(SDLK_BACKSPACE);
    hands.key(SDLK_BACKSPACE);
    hands.key(SDLK_BACKSPACE);
    hands.type("zeppelin");
    hands.type("_9");
    hands.key(SDLK_RETURN);
    expect(window.typing() == nullptr && nameOf(page) == new_name, "the new name shows at once");
    std::printf("      %s\n", window.message().c_str());
    hands.picture("renamed");
    expect(readText(list).find("MODEL(281, " + new_name + ", \"blimp01.bmp\")") != std::string::npos && readText(test).find(new_name) != std::string::npos,
           "it is in the copy's list and sources");
    hands.key(SDLK_Z, SDL_KMOD_LCTRL);
    expect(nameOf(page) == "MODEL_BLIMP" && readText(list) == list_before && readText(test) == test_before, "Ctrl Z undoes all of it");
    page.show(AssetKind::MODEL, 288);
    hands.clickRow("viewer.models.confirm");
    expect(page.shown()->mark == NameMark::SURE && readText(list) != list_before, "a name can be confirmed");
    hands.clickRow("viewer.models.undo");
    expect(page.shown()->mark == NameMark::LIKELY && readText(list) == list_before, "and that undone");
}

std::size_t worldSize(Drawing& drawing, ShownArea area) { return worldInstances(drawing, area).size(); }

// Without a limit, once around: with the other areas hidden nothing of them may be drawn, and shown they have
// to come into view somewhere. A picture of both is taken where they differ most.
void lookAround(Hands& hands, Drawing& drawing, const std::string& name) {
    WorldPage& page = hands.window().world();
    const std::uint64_t most = worldSize(drawing, page.eyes()[0].area);
    const auto count = [&] {
        for (int i = 0; i < 4; i++) hands.turn();  // the numbers are those of an earlier picture
        return drawing.renderer->stats().instances_drawn;
    };
    const auto turnOn = [&] {
        hands.press({300, 200}, SDL_BUTTON_LEFT, true);
        hands.point({360, 200});
        hands.press({360, 200}, SDL_BUTTON_LEFT, false);
    };
    hands.key(SDLK_G);
    hands.key(SDLK_G);
    expect(drawing.renderer->settings().draw_distance == DrawDistance::NO_LIMIT, "without a limit");
    // High enough to see over the hills.
    hands.stick(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, 32000);
    const double ground = page.eyes()[0].camera.eye.z;
    for (int i = 0; i < 600 && page.eyes()[0].camera.eye.z < ground + 250; i++) {
        SDL_Delay(16);
        hands.turn();
    }
    hands.stick(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, 0);
    float turned = 0;
    std::uint64_t hidden_most = 0;
    std::uint64_t greatest = 0;
    int steps = 0;
    while (steps < 100 && turned < 6.2832f) {
        const std::uint64_t hidden = count();
        hands.key(SDLK_O);
        const std::uint64_t shown = count();
        if (shown > hidden + greatest) {
            greatest = shown - hidden;
            hands.picture(name + "_others_shown");
            hands.key(SDLK_O);
            hands.picture(name + "_others_hidden");
        } else {
            hands.key(SDLK_O);
        }
        hidden_most = std::max(hidden_most, hidden);
        const float before = page.eyes()[0].camera.heading;
        turnOn();
        turned += std::abs(std::remainder(page.eyes()[0].camera.heading - before, 6.2831853f));
        steps++;
    }
    std::printf("      %s: %d steps around, at most %d of its %d things drawn, and up to %d more with the other areas\n", name.c_str(), steps,
                static_cast<int>(hidden_most), static_cast<int>(most), static_cast<int>(greatest));
    expect(steps < 100 && hidden_most <= most, "hidden, only its own things are drawn");
    expect(greatest > 0, "shown, the others can be seen");
    hands.key(SDLK_G);
}

void testAreas(Hands& hands, Drawing& drawing) {
    const WorldMap& world = drawing.assets.world;
    WorldPage& page = hands.window().world();
    const ContentList<Track>& tracks = drawing.assets.tracks;
    std::set<int> areas;
    int arena_track = -1;
    const int island = *page.eyes()[0].area;
    for (std::uint32_t i = 0; i < tracks.size(); i++) {
        const TrackPlace& start = tracks[i].value.start;
        const int area = world.areaAt(start.x, start.y);
        areas.insert(area);
        if (area != island && arena_track < 0) {
            arena_track = static_cast<int>(i);
        }
    }
    expect(island != WorldCell::NO_AREA && areas.size() > 1 && !areas.contains(WorldCell::NO_AREA), "every track is in an area, and not all in the same");

    // All things are in exactly one area, and only in that one.
    std::set<int> all_areas;
    for (const WorldCell& cell : world.cells) {
        if (cell.exists) {
            all_areas.insert(cell.area);
        }
    }
    std::size_t sum = 0;
    bool is_apart = true;
    for (const int area : all_areas) {
        const std::vector<Instance> things = worldInstances(drawing, area);
        sum += things.size();
        for (const Instance& thing : things) {
            // Things may lean over the edge of their cell, but the areas have a gap between them.
            const int there = world.areaAt(static_cast<float>(thing.position.x), static_cast<float>(thing.position.y));
            is_apart &= there == area || there == WorldCell::NO_AREA;
        }
        std::printf("      area %d: %d things\n", area, static_cast<int>(things.size()));
    }
    expect(is_apart && sum == worldSize(drawing, std::nullopt), "nothing of an area is in another, and nothing is missing");

    // As it is drawn: from high above the island, looking at an arena.
    const auto drawn = [&] {
        hands.turn();
        hands.turn();
        return drawing.renderer->stats().instances_drawn;
    };
    hands.key(SDLK_TAB);
    expect(hands.window().page() == PAGE_WORLD, "Tab is the other page");
    page.goToTrack(arena_track);
    expect(page.eyes()[0].area != island, "an arena's track shows the arena");
    const std::uint64_t arena_only = drawn();
    hands.picture("arena");
    hands.key(SDLK_O);
    expect(page.showsOtherAreas() && drawn() >= arena_only, "O shows the others too");
    hands.button(SDL_GAMEPAD_BUTTON_WEST);
    expect(!page.showsOtherAreas(), "the gamepad's X hides them again");
    hands.clickRow("viewer.world.other_areas");
    expect(page.showsOtherAreas(), "and the menu shows them");
    hands.picture("arena_with_others");
    hands.clickRow("viewer.world.other_areas");

    page.goToTrack(0);
    lookAround(hands, drawing, "island");
    page.goToTrack(arena_track);
    lookAround(hands, drawing, "arena");
    page.goToTrack(0);
    const std::uint64_t island_only = drawn();
    // Away from the ground, all the way to the arena: still the island.
    hands.stick(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, 32000);
    for (int i = 0; i < 100; i++) hands.turn();
    hands.stick(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, 0);
    expect(page.eyes()[0].camera.eye.z > 20 && page.eyes()[0].area == island, "flying away doesn't change the area");
    std::printf("      drawn: %d on the island, %d in the arena\n", static_cast<int>(island_only), static_cast<int>(arena_only));
    expect(island_only > 0 && arena_only > 0, "something is drawn in both");
    page.goToTrack(0);
}

void testWorld(Hands& hands, Viewer& viewer, Drawing& drawing) {
    WorldPage& page = hands.window().world();
    hands.point({400, 200});
    hands.picture("world");
    hands.key(SDLK_G);
    hands.key(SDLK_G);
    hands.picture("world_no_limit");
    hands.key(SDLK_G);
    expect(drawing.renderer->settings().draw_distance == DrawDistance::N64, "G goes round the draw distances");
    hands.key(SDLK_F);
    hands.key(SDLK_F);

    const Vec3d before = page.eyes()[0].camera.eye;
    hands.keyGoes(true, SDLK_W);
    for (int i = 0; i < 20; i++) hands.turn();
    hands.keyGoes(false, SDLK_W);
    hands.turn();
    const Vec3d after = page.eyes()[0].camera.eye;
    hands.turn();
    const Vec3d stopped = page.eyes()[0].camera.eye;
    expect(std::hypot(after.x - before.x, after.y - before.y) > 0.1 && stopped.x == after.x, "W flies until it is let go");
    const float heading = page.eyes()[0].camera.heading;
    hands.press({400, 200}, SDL_BUTTON_LEFT, true);
    hands.point({460, 200});
    hands.press({460, 200}, SDL_BUTTON_LEFT, false);
    expect(page.eyes()[0].camera.heading > heading, "dragging looks around");

    // All tracks by their row.
    std::set<int> visited;
    for (std::size_t i = 0; i < drawing.assets.tracks.size(); i++) {
        hands.clickRow("viewer.world.track");
        visited.insert(page.eyes()[0].track);
    }
    expect(visited.size() == 58, "the start of each of the 58 tracks");

    hands.key(SDLK_2);
    hands.picture("world_2_views");
    hands.key(SDLK_4);
    page.goToTrack(3);
    hands.click(WorldPage::viewRect(3, 4, hands.window().pictureArea()));
    expect(page.chosenView() == 3, "a click steers another view");
    for (int i = 0; i < 9; i++) hands.clickRow("viewer.world.track");
    hands.button(SDL_GAMEPAD_BUTTON_NORTH);
    expect(page.chosenView() == 0, "the gamepad's Y goes on to the next");
    hands.picture("world_4_views");

    hands.key(SDLK_N, SDL_KMOD_LCTRL);
    hands.clickRow("viewer.world.new_window");
    expect(viewer.windows().size() == 3 && hands.window(1).page() == PAGE_WORLD, "Ctrl N and the menu open more windows");
    hands.key(SDLK_1, SDL_KMOD_NONE, 1);
    hands.window(1).world().goToTrack(20);
    expect(hands.window(1).world().eyes().size() == 1 && page.eyes().size() == 4 && page.eyes()[0].track != 20, "each with its own cameras");
    const int sizes[][2] = {{800, 600}, {1500, 500}, {640, 480}, {700, 900}, {1280, 720}};
    for (const auto& size : sizes) {
        SDL_SetWindowSize(hands.window(1).sdlWindow(), size[0], size[1]);
        SDL_SetWindowSize(hands.window(0).sdlWindow(), size[1] + 200, size[0]);
        for (int i = 0; i < 10; i++) hands.turn();
    }
    SDL_MinimizeWindow(hands.window(2).sdlWindow());
    for (int i = 0; i < 10; i++) hands.turn();
    SDL_RestoreWindow(hands.window(2).sdlWindow());
    hands.key(SDLK_F11, SDL_KMOD_NONE, 1);
    for (int i = 0; i < 10; i++) hands.turn();
    hands.key(SDLK_F11, SDL_KMOD_NONE, 1);
    for (int i = 0; i < 10; i++) hands.turn();
    hands.key(SDLK_W, SDL_KMOD_LCTRL, 1);
    expect(viewer.windows().size() == 2, "Ctrl W closes one");
    hands.click(ViewerWindow::tabRect(PAGE_COUNT), 0.5f, SDL_BUTTON_LEFT, 1);
    expect(viewer.windows().size() == 1 && viewer.isOpen(), "the cross another");
    hands.key(SDLK_1);
    SDL_SetWindowSize(hands.window().sdlWindow(), 1280, 720);
    hands.key(SDLK_TAB);
    expect(hands.window().page() == PAGE_MODELS, "Tab goes back to the models");
    hands.key(SDLK_ESCAPE);
    expect(!viewer.isOpen(), "Escape leaves the viewer");
}

// What the program itself has taken and not given back. The memory of the whole process also has what the
// graphics driver keeps for later, which jumps up and down by hundreds of MB.
std::size_t memoryUsed() {
    HANDLE heaps[256];
    const DWORD count = std::min<DWORD>(GetProcessHeaps(256, heaps), 256);
    std::size_t used = 0;
    for (DWORD i = 0; i < count; i++) {
        PROCESS_HEAP_ENTRY entry = {};
        HeapLock(heaps[i]);
        while (HeapWalk(heaps[i], &entry)) {
            used += (entry.wFlags & PROCESS_HEAP_ENTRY_BUSY) != 0 ? entry.cbData : 0;
        }
        HeapUnlock(heaps[i]);
    }
    return used;
}

// Opens and closes all of it again and again. The first times fill caches. Returns how much the validation said.
int testInAndOut(Settings settings, const ViewerFolders& folders, const std::string& folder, int times) {
    settings.vsync = true;
    std::string problem;
    int validation = 0;
    std::vector<std::size_t> memory;
    for (int i = 0; i < times; i++) {
        {
            const std::unique_ptr<Drawing> drawing = startDrawing(settings, problem);
            Viewer viewer(*drawing, settings, folders);
            Hands hands(viewer, *drawing, folder);
            hands.turn();
            hands.key(SDLK_TAB);
            hands.key(SDLK_4);
            hands.key(SDLK_N, SDL_KMOD_LCTRL);
            for (int turn = 0; turn < 5; turn++) hands.turn();
            validation += drawing->renderer->stats().validation_messages;
        }
        memory.push_back(memoryUsed());
        std::printf("      %2d times: %.1f MB\n", i + 1, static_cast<double>(memory.back()) / 1048576);
    }
    // It jumps by some 80 MB from one time to the next, so the least of five early ones is compared with that of the last five.
    if (times >= 15) {
        const auto least = [&](int first) { return *std::min_element(memory.begin() + first, memory.begin() + first + 5); };
        expect(least(times - 5) < least(5) + 8 * 1048576, "the memory doesn't grow");
    }
    return validation;
}

void run(const std::string& rom, const std::string& folder) {
    const fs::path sources = fs::path(folder) / "sources";
    fs::remove_all(sources);
    for (const char* const part : {"src", "tests"}) {
        fs::create_directories(sources);
        fs::copy(fs::path(PORT_FOLDER) / part, sources / part, fs::copy_options::recursive);
    }
    const ViewerFolders folders = {sources, fs::path(folder) / "asset_names.txt"};
    Settings settings;
    settings.vsync = false;
    std::string problem;
    expect(!startDrawing(settings, problem) && problem == langText("launcher.start.refused"), "without a ROM it says so");
    settings.rom_path = folder + "/nowhere.z64";
    expect(!startDrawing(settings, problem) && problem == langText("rom.cant_open"), "also if it is gone");
    settings.rom_path = std::string(PORT_FOLDER) + "/README.md";
    expect(!startDrawing(settings, problem) && problem == langText("rom.wrong_game"), "or something else");
    settings.rom_path = rom;
    int validation = 0;
    {
        const std::unique_ptr<Drawing> drawing = startDrawing(settings, problem);
        expect(drawing != nullptr, "the ROM is loaded and Vulkan started");
        if (!drawing) {
            std::printf("      %s\n", problem.c_str());
            return;
        }
        Viewer viewer(*drawing, settings, folders);
        expect(viewer.isOpen(), "it has a window");
        Hands hands(viewer, *drawing, folder);
        hands.turn();
        testModels(hands);
    testAnimations(hands);
        testNames(hands, sources);
        testAreas(hands, *drawing);
        testWorld(hands, viewer, *drawing);
        validation += drawing->renderer->stats().validation_messages;
    }

    validation += testInAndOut(settings, folders, folder, 20);
    expect(validation == 0, "Vulkan's validation has nothing to say");
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 3 && argc != 4) {
        return 2;
    }
    const std::string folder = argv[2];
    installCrashHandler({fs::path(folder) / "crashes", "viewer_test", "", ""});
    std::FILE* ignored = nullptr;
    if (freopen_s(&ignored, (folder + "/output.txt").c_str(), "w", stdout) != 0) {
        return 1;
    }
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    LogWatch log;
    loadLanguages(std::string(PORT_FOLDER) + "/lang");
    SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy");
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
        return 1;
    }
    // On a busy PC the graphics driver alone can take 25 seconds to close. This is for real standstills.
    startWatchdog(60);
    if (argc == 4) {
        Settings settings;
        settings.rom_path = argv[1];
        expect(testInAndOut(settings, {"", fs::path(folder) / "asset_names.txt"}, folder, std::atoi(argv[3])) == 0, "nothing from Vulkan's validation");
    } else {
        run(argv[1], folder);
    }
    stopWatchdog();
    SDL_Quit();
    const int problems = log.problems();
    std::printf("      %d warnings and errors\n", problems);
    expect(problems <= (argc == 4 ? 0 : 1), "nothing else in the log than the file that isn't the ROM");
    return finishTest("viewer_test");
}
