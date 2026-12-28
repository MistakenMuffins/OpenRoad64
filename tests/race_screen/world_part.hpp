// The part "world" of ride_test: the World Editor as somebody uses it, with mouse and keys, and then a race through what he
// has made.
#pragma once

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <format>
#include <fstream>
#include <string>

#include "../attachments_mod.hpp"
#include "../check_test.hpp"
#include "../render/render_test_tools.hpp"
#include "debug/watchdog.hpp"
#include "game/race/race_content.hpp"
#include "net/world_parts.hpp"
#include "world_editor/world_editor.hpp"
#include "worlds/road_ground.hpp"

// A WorldEditor and what is done with it.
class EditorHands {
public:
    EditorHands(Drawing& drawing, const Settings& settings, const std::filesystem::path& mods, std::string folder)
        : editor(drawing, settings, mods, nullptr), m_drawing(drawing), m_folder(std::move(folder)) {
        if (editor.hasWindow()) {
            SDL_SetWindowSize(editor.window().window(), 1280, 720);
            SDL_SyncWindow(editor.window().window());
        }
    }

    WorldEditor editor;

    void go(double seconds) {
        for (const Uint64 end = m_now + static_cast<Uint64>(seconds * 1e9); m_now < end;) {
            reportAlive();
            m_now += SDL_NS_PER_SECOND / 30;
            editor.draw(m_now);
        }
    }
    Picture picture(const std::string& name) {
        const ImageId image = m_drawing.renderer->addImage(1920, 1080);
        Frame frame = editor.frame(1920, 1080);
        frame.window = {};
        frame.image = image;
        expect(m_drawing.renderer->draw({&frame, 1}) == DrawResult::DRAWN, "a picture is drawn");
        Picture picture = m_drawing.renderer->readImage(image);
        savePicture(picture, std::format("{}/world_{}.ppm", m_folder, name));
        m_drawing.renderer->remove(image);
        editor.frame();
        return picture;
    }
    void mouse(SDL_FPoint at, Uint32 type, Uint8 button = 0) {
        int width = 0, height = 0;
        SDL_GetWindowSize(editor.window().window(), &width, &height);
        const float scale = static_cast<float>(height) / 1080;
        const SDL_FPoint zero = editor.window().toLayout(0, 0);
        SDL_Event event = {};
        event.type = type;
        if (type == SDL_EVENT_MOUSE_MOTION) {
            event.motion.x = (at.x - zero.x) * scale;
            event.motion.y = (at.y - zero.y) * scale;
        } else {
            event.button.x = (at.x - zero.x) * scale;
            event.button.y = (at.y - zero.y) * scale;
            event.button.button = button;
        }
        editor.handleEvent(event);
    }
    void moveTo(SDL_FPoint at) { mouse(at, SDL_EVENT_MOUSE_MOTION); }
    void down(SDL_FPoint at, Uint8 button = SDL_BUTTON_LEFT) {
        moveTo(at);
        mouse(at, SDL_EVENT_MOUSE_BUTTON_DOWN, button);
    }
    void click(SDL_FPoint at, Uint8 button = SDL_BUTTON_LEFT) {
        down(at, button);
        mouse(at, SDL_EVENT_MOUSE_BUTTON_UP, button);
    }
    void drag(SDL_FPoint from, SDL_FPoint to, Uint8 button = SDL_BUTTON_LEFT) {
        down(from, button);
        moveTo({(from.x + to.x) / 2, (from.y + to.y) / 2});
        moveTo(to);
        mouse(to, SDL_EVENT_MOUSE_BUTTON_UP, button);
    }
    void key(SDL_Keycode code, SDL_Scancode place = SDL_SCANCODE_UNKNOWN, SDL_Keymod with = SDL_KMOD_NONE, bool is_down = true) {
        SDL_Event event = {};
        event.type = is_down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
        event.key.key = code;
        event.key.scancode = place != SDL_SCANCODE_UNKNOWN ? place : SDL_GetScancodeFromKey(code, nullptr);
        event.key.mod = with;
        event.key.down = is_down;
        editor.handleEvent(event);
    }
    void type(const char* letters) {
        SDL_Event event = {};
        event.type = SDL_EVENT_TEXT_INPUT;
        event.text.text = letters;
        editor.handleEvent(event);
    }
    void padButton(SDL_GamepadButton button) {
        SDL_Event event = {};
        event.type = SDL_EVENT_GAMEPAD_BUTTON_DOWN;
        event.gbutton.button = static_cast<Uint8>(button);
        event.gbutton.down = true;
        editor.handleEvent(event);
    }
    void stick(SDL_GamepadAxis axis, Sint16 value) {
        SDL_Event event = {};
        event.type = SDL_EVENT_GAMEPAD_AXIS_MOTION;
        event.gaxis.axis = static_cast<Uint8>(axis);
        event.gaxis.value = value;
        editor.handleEvent(event);
    }
    SDL_FPoint middleOfControl(int id, float across = 0.5f) {
        for (const WorldEditor::Control& control : editor.controls()) {
            if (control.id == id) {
                return {control.rect.x + control.rect.w * across, control.rect.y + control.rect.h / 2};
            }
        }
        expect(false, std::format("control {} is there", id).c_str());
        return {};
    }
    void press(int id, float across = 0.5f) { click(middleOfControl(id, across)); }
    void pressRow(const std::string& name) {
        for (const WorldEditor::Control& control : editor.controls()) {
            if (control.id >= WorldEditor::LIST_ROW && control.label == name) {
                press(control.id);
                return;
            }
        }
        expect(false, ("the list has " + name).c_str());
    }
    SDL_FPoint seenAt(const Vec3f& place) {
        const std::optional<SDL_FPoint> at = editor.camera().onScreen(place);
        expect(at.has_value(), "the place is in the picture");
        return at.value_or(SDL_FPoint{});
    }

private:
    Drawing& m_drawing;
    std::string m_folder;
    Uint64 m_now = SDL_NS_PER_SECOND;
};

inline bool isNear(float a, float b, float most) { return std::abs(a - b) <= most; }

// Leaves a mod "my_world" in `mods`, with props and a road for races beside a track.
inline void testWorldEditor(Drawing& drawing, const Settings& settings, const std::filesystem::path& mods, const std::string& folder) {
    std::filesystem::remove_all(mods);
    // Another mod with a model of its own, which has stood there before.
    const TrackPlace town = drawing.assets.tracks.find(*TextId::parse("base:track_downtown"))->start;
    const std::optional<GroundSample> town_ground = groundNear(drawing.assets.world, town.x, town.y, 0);
    const Vec3f statue = {town.x + 9 * std::cos(town.heading), town.y + 9 * std::sin(town.heading), town_ground ? town_ground->height : 0};
    std::filesystem::create_directories(mods / "park" / "models");
    std::ofstream(mods / "park" / "mod.json") << R"({"id": "park", "version": 1, "name": "Park", "kind": "gameplay"})";
    std::ofstream(mods / "park" / "models" / "model_statue.glb", std::ios::binary) << attachments_mod::boxAsGlb(2, 3, 1, 0, attachments_mod::plateAsPng());
    std::ofstream(mods / "park" / "world.json") << std::format(R"({{"objects": [{{"model": "park:model_statue", "lights": {{"glow": [[0, 0, 3.5, 2, "#ff2020"]]}}}}],
        "props": [{{"model": "park:model_statue", "place": [{:.3f}, {:.3f}, {:.3f}]}}, {{"model": "park:model_gone", "place": [0, 0, 0]}}]}})", statue.x, statue.y, statue.z);
    const std::uint32_t before = checksumOf(raceContent(drawing.assets));
    {
        EditorHands hands(drawing, settings, mods, folder);
        WorldEditor& editor = hands.editor;
        expect(editor.hasWindow() && !editor.isDone() && editor.document().mod() == "park", "the World Editor opens, with the mod that has a world");
        while (editor.document().mod() != WorldDocument::FIRST_MOD) {
            hands.press(WorldEditor::WORLD, 0.9f);
        }
        hands.go(0.2);
        const Picture day = hands.picture("first");

        // The camera.
        const Vec3f start = editor.camera().eye();
        hands.key(SDLK_F);
        expect(editor.isFlying(), "F flies");
        hands.key(SDLK_W, SDL_SCANCODE_W);
        hands.go(0.5);
        hands.picture("flying");
        hands.key(SDLK_W, SDL_SCANCODE_W, SDL_KMOD_NONE, false);
        hands.key(SDLK_F);
        expect(!editor.isFlying() && isNear(RR_vec3Distance(editor.camera().eye(), start), 20, 4), "so far as it is fast");
        const Vec3f focus = editor.camera().focus();
        hands.drag({1100, 500}, {1300, 500}, SDL_BUTTON_MIDDLE);
        expect(RR_vec3Distance(editor.camera().eye(), start) > 5 && !std::isnan(focus.x), "the middle button turns the view");
        hands.key(SDLK_KP_7, SDL_SCANCODE_KP_7);
        expect(editor.camera().ahead().z < -0.99f, "7 looks from above");
        hands.go(0.1);
        hands.picture("above");
        hands.key(SDLK_KP_1, SDL_SCANCODE_KP_1);
        expect(editor.camera().ahead().y > 0.99f, "1 looks ahead");

        // The time of day.
        const TrackPlace track = drawing.assets.tracks.find(*TextId::parse("base:track_downtown"))->start;
        const std::optional<GroundSample> ground = groundNear(drawing.assets.world, track.x, track.y, 0);
        const Vec3f place = {track.x, track.y, ground ? ground->height : 0};
        editor.camera().lookFrom(place, 45, track.heading + 0.5f, -0.35f);
        hands.go(0.1);
        hands.picture("town_day");
        hands.press(WorldEditor::TIME, 0.95f);
        expect(isNear(editor.hour(), 22.8f, 0.1f), "a click on the slider sets the time");
        hands.go(0.1);
        const Picture night = hands.picture("town_night");
        expect(night.pixels != day.pixels, "it is night");
        hands.press(WorldEditor::TIME, 0.5f);

        // What the other mod has put there.
        hands.moveTo(hands.seenAt(RR_vec3Add(statue, {0, 0, 1.5f})));
        hands.go(0.1);
        hands.picture("other_mod");
        hands.click(hands.seenAt(RR_vec3Add(statue, {0, 0, 1.5f})));
        expect(editor.original() != nullptr && editor.original()->model.text() == "park:model_statue" && editor.selection().isEmpty(), "another mod's thing is only looked at");
        hands.press(WorldEditor::DELETE_IT);
        expect(!editor.message().empty(), "and can't be deleted");
        hands.press(WorldEditor::NONE);

        // A prop by drag and drop.
        hands.press(WorldEditor::SEARCH);
        hands.type("taxi");
        const auto isRow = [](const WorldEditor::Control& control) { return control.id >= WorldEditor::LIST_ROW; };
        const std::vector<WorldEditor::Control> found = editor.controls();
        expect(std::ranges::count_if(found, isRow) >= 1, "the search finds it");
        const int row = std::ranges::find_if(found, isRow)->id;
        const SDL_FPoint target = hands.seenAt(place);
        hands.down(hands.middleOfControl(row));
        hands.moveTo({900, 700});
        hands.moveTo(target);
        hands.go(0.1);
        hands.picture("dragging");
        hands.mouse(target, SDL_EVENT_MOUSE_BUTTON_UP, SDL_BUTTON_LEFT);
        const auto& props = editor.document().world().props;
        expect(props.size() == 1 && editor.selection().props.contains(0), "it is dropped into the world, and selected");
        if (props.empty()) {
            return;
        }
        expect(isNear(props[0].position.z, place.z, 0.5f) && isNear(props[0].position.x, place.x, 1), "it stands on the ground");
        hands.go(0.3);
        hands.picture("placed");

        // Exactly, with numbers.
        const Vec3f old = props[0].position;
        hands.key(SDLK_G);
        hands.key(SDLK_X);
        hands.key(SDLK_5);
        hands.key(SDLK_RETURN);
        expect(isNear(props[0].position.x, old.x + 5, 0.01f) && props[0].position.y == old.y, "G X 5: five metres along x");
        hands.key(SDLK_R);
        hands.key(SDLK_9);
        hands.key(SDLK_0);
        hands.key(SDLK_RETURN);
        expect(props[0].turn.z == 90, "R 90 turns it");
        hands.key(SDLK_S);
        hands.key(SDLK_2);
        hands.key(SDLK_RETURN);
        expect(props[0].scale.x == 2 && props[0].scale.y == 2 && props[0].scale.z == 2, "S 2 makes it twice as large");
        hands.go(0.1);
        hands.picture("scaled");
        hands.key(SDLK_S);
        hands.key(SDLK_3);
        hands.key(SDLK_ESCAPE);
        expect(props[0].scale.x == 2, "Esc cancels");
        hands.key(SDLK_Z, SDL_SCANCODE_Z, SDL_KMOD_LCTRL);
        expect(props[0].scale.x == 1, "undo");
        hands.key(SDLK_Z, SDL_SCANCODE_Z, static_cast<SDL_Keymod>(SDL_KMOD_LCTRL | SDL_KMOD_LSHIFT));
        expect(props[0].scale.x == 2, "redo");

        // With the mouse alone.
        const Vec3f at = props[0].position;
        hands.moveTo(hands.seenAt(at));
        hands.press(WorldEditor::MOVE);
        hands.moveTo({1100, 600});
        hands.moveTo({1250, 600});
        hands.go(0.1);
        hands.picture("moving");
        hands.click({1250, 600});
        expect(RR_vec3Distance(props[0].position, at) > 1, "the button moves it too");
        hands.press(WorldEditor::COPY);
        hands.moveTo({1100, 700});
        hands.moveTo({1000, 760});
        hands.click({1000, 760});
        expect(props.size() == 2, "a copy");
        hands.press(WorldEditor::ALL);
        expect(editor.selection().props.size() == 2, "all of them");
        hands.press(WorldEditor::NONE);
        expect(editor.selection().isEmpty(), "none");
        hands.press(WorldEditor::ALL);
        hands.press(WorldEditor::FRAME);
        hands.go(0.1);
        hands.picture("framed");
        hands.click(hands.seenAt(RR_vec3Add(props[1].position, {0, 0, 1})));
        expect(editor.selection().props.size() == 1, "a click selects one");
        hands.press(WorldEditor::DELETE_IT);
        expect(props.size() == 1, "and it is deleted");
        hands.press(WorldEditor::UNDO);
        expect(props.size() == 2, "and back");

        // A zone for scripts.
        hands.press(WorldEditor::TAB_ZONES);
        hands.press(WorldEditor::NEW_ZONE);
        hands.moveTo(hands.seenAt(place));
        hands.go(0.1);
        hands.click(hands.seenAt(place));
        const auto& zones = editor.document().world().zones;
        expect(zones.size() == 1 && editor.selection().zones.contains(0) && zones[0].id.text() == "my_world:zone_1", "a zone is placed");
        if (zones.empty()) {
            return;
        }
        hands.press(WorldEditor::ZONE_NAME);
        for (int i = 0; i < 6; i++) {
            hands.key(SDLK_BACKSPACE);
        }
        hands.type("Cow crossing");
        hands.key(SDLK_RETURN);
        expect(zones[0].id.text() == "my_world:cow_crossing", "and gets a name");
        hands.press(WorldEditor::ZONE_RADIUS, 0.8f);
        hands.press(WorldEditor::ZONE_HEIGHT, 0.1f);
        expect(zones[0].radius == 11 && zones[0].height == 5, "radius and height apart");
        hands.key(SDLK_S);
        hands.key(SDLK_Z);
        hands.key(SDLK_2);
        hands.key(SDLK_RETURN);
        expect(zones[0].radius == 11 && zones[0].height == 10, "S Z 2 makes it higher");
        hands.press(WorldEditor::UNDO);
        expect(zones[0].height == 5, "undo");
        hands.press(WorldEditor::NONE);
        editor.camera().lookFrom(place, 45, track.heading + 0.5f, -0.35f);
        hands.click(hands.seenAt(RR_vec3Add(zones[0].position, {0, 0, 2.5f})));
        expect(editor.selection().zones.contains(0), "a click selects it");
        hands.go(0.1);
        hands.picture("zone");
        hands.press(WorldEditor::COPY);
        hands.moveTo({1500, 600});
        hands.click({1500, 600});
        expect(zones.size() == 2, "a copy");
        hands.press(WorldEditor::DELETE_IT);
        expect(zones.size() == 1, "which is deleted");
        // The lamps have a page of their own.
        const auto rows = [&] {
            std::vector<std::string> names;
            for (const WorldEditor::Control& control : editor.controls()) {
                if (isRow(control)) {
                    names.push_back(control.label);
                }
            }
            return names;
        };
        hands.press(WorldEditor::TAB_LIGHTS);
        hands.go(0.1);
        hands.picture("lights_page");
        const std::vector<std::string> lamps = rows();
        expect(std::ranges::any_of(lamps, [](const std::string& name) { return name.starts_with("street lamp"); }), "the street lamps are on the lights' page");
        expect(std::ranges::none_of(lamps, [](const std::string& name) { return name.starts_with("car ") || name.starts_with("bike "); }), "but no vehicles");
        hands.press(WorldEditor::TAB_PROPS);

        // The original's own things are only looked at, and copied.
        const SceneryItem* lamp = nullptr;
        for (const WorldCell& cell : drawing.assets.world.cells) {
            for (const SceneryItem& item : cell.scenery) {
                const auto lights = drawing.assets.object_lights.find(item.model);
                const bool is_lit = lights != drawing.assets.object_lights.end() && std::ranges::any_of(lights->second, [](const ObjectLight& light) { return light.kind == LightKind::STREET || light.kind == LightKind::LANTERN; });
                if (lamp == nullptr && item.is_here && is_lit) {
                    lamp = &item;
                }
            }
        }
        expect(lamp != nullptr, "the world has lamps");
        if (lamp != nullptr) {
            hands.press(WorldEditor::TIME, 0.95f);
            editor.camera().lookFrom(RR_vec3Add(lamp->position, {0, 0, 2}), 30, 0.6f, -0.25f);
            hands.go(0.2);
            hands.picture("lamps");
            hands.press(WorldEditor::TIME, 0.5f);
            hands.press(WorldEditor::NONE);
            hands.click(hands.seenAt(RR_vec3Add(lamp->position, {0, 0, 0.5f})));
            expect(editor.selection().props.empty(), "nothing of the original is selected as one's own");
            hands.go(0.1);
            hands.picture("original");
        }
        // A road of its own, beside the way of a race.
        hands.press(WorldEditor::TAB_RACES);
        hands.go(0.1);
        hands.press(WorldEditor::LIST_ROW);
        hands.go(0.1);
        expect(editor.lines() != nullptr && editor.lines()->path != nullptr && !editor.lines()->police.empty(), "the way of a race");
        hands.press(WorldEditor::SHOW_PEOPLE);
        hands.press(WorldEditor::SHOW_POLICE);
        hands.go(0.1);
        hands.picture("race_start");
        editor.camera().lookFrom(editor.camera().focus(), 900, editor.camera().heading(), -0.8f);
        hands.go(0.1);
        hands.picture("race");

        hands.press(WorldEditor::TAB_ROADS);
        hands.press(WorldEditor::NEW_ROAD);
        for (const SDL_FPoint& point : {SDL_FPoint{700, 750}, {900, 620}, {1150, 640}, {1350, 480}, {1600, 460}}) {
            hands.click(point);
        }
        hands.go(0.2);
        hands.picture("drawing_road");
        hands.click({1200, 300}, SDL_BUTTON_RIGHT);
        const auto& roads = editor.document().world().roads;
        expect(roads.size() == 1 && roads[0].points.size() == 5, "a road with five points");
        hands.press(WorldEditor::ROAD_RACE);
        expect(roads[0].is_race && editor.message().empty(), "for races");
        hands.press(WorldEditor::ROAD_MIDDLE, 0.8f);
        hands.press(WorldEditor::ROAD_MIDDLE, 0.8f);
        expect(roads[0].middle == MiddleLine::DOUBLE, "with a double line");
        const Vec3f third = roads[0].points[2].position;
        editor.camera().lookFrom(third, 70, 0.4f, -0.4f);
        hands.go(0.2);
        hands.picture("road");
        editor.camera().lookFrom(third, 250, 0.4f, -0.5f);
        hands.go(0.1);
        hands.click(hands.seenAt(third));
        expect(editor.selection().points.contains(2), "one of its points is selected");
        hands.key(SDLK_G);
        hands.key(SDLK_Z);
        hands.key(SDLK_8);
        hands.key(SDLK_RETURN);
        expect(roads[0].points[2].lift == 8, "and lifted");
        hands.go(0.2);
        hands.picture("bridge");
        hands.press(WorldEditor::UNDO);
        hands.press(WorldEditor::TAB_RACES);
        hands.go(0.1);
        expect(drawing.assets.tracks.find(*TextId::parse("my_world:road_1")) != nullptr, "it is a race too");

        // A gamepad alone can do it too.
        hands.stick(SDL_GAMEPAD_AXIS_LEFTY, -32000);
        const Vec3f flew_from = editor.camera().eye();
        hands.go(0.3);
        hands.stick(SDL_GAMEPAD_AXIS_LEFTY, 0);
        expect(RR_vec3Distance(editor.camera().eye(), flew_from) > 5, "the stick flies");
        hands.padButton(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER);
        hands.padButton(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER);
        for (int i = 0; i < 6; i++) {
            hands.padButton(SDL_GAMEPAD_BUTTON_DPAD_DOWN);
        }
        hands.go(0.1);
        hands.picture("gamepad");

        // Saving.
        hands.key(SDLK_ESCAPE);
        hands.key(SDLK_ESCAPE);
        hands.press(WorldEditor::SAVE);
        expect(!editor.isDone(), "Esc loses nothing");
        hands.press(WorldEditor::TAB_ROADS);
        hands.press(WorldEditor::ROAD_COLOR, 0.8f);
        hands.press(WorldEditor::BACK);
        expect(!editor.isDone(), "it asks before anything is lost");
        hands.press(WorldEditor::SAVE);
        expect(std::filesystem::exists(mods / "my_world" / "world.json") && std::filesystem::exists(mods / "my_world" / "mod.json"), "saved as a mod");
        hands.press(WorldEditor::BACK);
        expect(editor.isDone(), "Back ends it");
    }
    expect(drawing.assets.world.added == 0 && drawing.roads.empty() && checksumOf(raceContent(drawing.assets)) == before, "afterwards the world is the original's");
    {
        EditorHands hands(drawing, settings, mods, folder);
        const WorldFile& world = hands.editor.document().world();
        expect(hands.editor.document().mod() == "my_world" && world.props.size() == 2 && world.roads.size() == 1 && world.zones.size() == 1, "it is there again");
    }
}
