// The part "world" of ride_test: the World Editor as somebody uses it, with mouse and keys, and then a race through what he
// has made.
#pragma once

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <format>
#include <fstream>
#include <set>
#include <string>

#include "../attachments_mod.hpp"
#include "../check_test.hpp"
#include "editor_hands.hpp"
#include "game/race/race_content.hpp"
#include "game/race/track_path.hpp"
#include "net/world_parts.hpp"
#include "world_editor/world_editor.hpp"
#include "worlds/road_ground.hpp"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#undef near
#undef far
#endif

using EditorHands = HandsOf<WorldEditor>;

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
        EditorHands hands(drawing, settings, mods, folder + "/world_");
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
        const Vec3f zone_before = zones[0].position;
        const SDL_FPoint zone_grip = hands.seenAt(RR_vec3Add(zone_before, {0, 0, 2.5f}));
        hands.drag(zone_grip, {zone_grip.x + 60, zone_grip.y + 30});
        expect(RR_vec3Distance(zones[0].position, zone_before) > 0.5f, "a zone can be dragged");
        hands.press(WorldEditor::UNDO);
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
        // Its first point on the race's road, which it is hooked onto. The others anywhere, also over roads.
        const auto& roads = editor.document().world().roads;
        const float far_heading = editor.camera().heading();
        const Vec3f on_road = editor.camera().focus();
        editor.camera().lookFrom(on_road, 80, far_heading, -0.8f);
        hands.moveTo(hands.seenAt(on_road));
        hands.go(0.1);
        expect(editor.showsHook(), "it shows where the road would be hooked on");
        hands.picture("hook");
        SDL_SetModState(SDL_KMOD_ALT);
        hands.go(0.1);
        expect(!editor.showsHook(), "but not with Alt");
        SDL_SetModState(SDL_KMOD_NONE);
        hands.click(hands.seenAt(on_road));
        expect(roads.size() == 1 && roads[0].points.size() == 1 && roads[0].start_hook && roads[0].look != RoadLook::AUTOMATIC && roads[0].look != RoadLook::PAINTED, "a road that begins at another one, and is of its kind");
        editor.camera().lookFrom(on_road, 900, far_heading, -0.8f);
        SDL_SetModState(SDL_KMOD_ALT);
        for (const SDL_FPoint& point : {SDL_FPoint{1000, 480}, {850, 380}, {650, 420}, {520, 330}}) {
            hands.click(point);
        }
        SDL_SetModState(SDL_KMOD_NONE);
        hands.go(0.2);
        hands.picture("drawing_road");
        hands.click({1200, 300}, SDL_BUTTON_RIGHT);
        expect(roads.size() == 1 && roads[0].points.size() == 5 && !roads[0].end_hook, "a road with five points");
        editor.camera().lookFrom(roads[0].points[0].position, 80, far_heading, -0.8f);
        hands.go(0.2);
        hands.picture("hooked");
        const auto edge = edgeOfGame(drawing.assets.world, roads[0].points[0].position, 5);
        const std::optional<MouthPlan> plan = edge ? possibleMouth(drawing.assets.world, *edge, roads[0].width / 2) : std::nullopt;
        const Vec3f to_second = RR_vec3Sub(roads[0].points[1].position, roads[0].points[0].position);
        expect(plan && RR_vec2Dot(plan->out(), {to_second.x, to_second.y}) > 0, "it leaves the old road on the side where its second point is");
        const Vec3f hooked_at = roads[0].points[0].position;
        hands.click(hands.seenAt(hooked_at));
        expect(editor.selection().points.contains(0), "its first point is selected");
        const auto moveBy = [&](const Vec3f& way) {
            hands.key(SDLK_G);
            hands.moveTo(hands.seenAt(RR_vec3Add(roads[0].points[0].position, way)));
            hands.click(hands.seenAt(RR_vec3Add(hooked_at, way)));
        };
        hands.press(WorldEditor::HOOK_ENDS);
        expect(!roads[0].start_hook, "a button frees the end");
        hands.press(WorldEditor::HOOK_ENDS);
        expect(roads[0].start_hook && RR_vec3Distance(roads[0].points[0].position, hooked_at) < 1, "and hooks it on again");
        hands.moveTo(hands.seenAt(hooked_at));
        moveBy({3, 3, 0});
        expect(roads[0].start_hook.has_value(), "moved a little it stays at the road's edge");
        SDL_SetModState(SDL_KMOD_ALT);
        hands.moveTo(hands.seenAt(roads[0].points[0].position));
        moveBy({3, 3, 0});
        SDL_SetModState(SDL_KMOD_NONE);
        expect(!roads[0].start_hook, "and with Alt it lets go");
        hands.press(WorldEditor::UNDO);
        expect(roads[0].start_hook.has_value(), "undo");
        if (plan) {
            const float apart = plan->reach() * 1.3f;
            hands.press(WorldEditor::NEW_ROAD);
            hands.click(hands.seenAt({hooked_at.x + plan->out().y * apart, hooked_at.y - plan->out().x * apart, hooked_at.z}));
            expect(roads.size() == 2 && roads[1].start_hook && RR_vec3Distance(roads[1].points[0].position, hooked_at) > plan->reach() * 1.9f, "another road beside it doesn't cut its lines");
            hands.click({1200, 300}, SDL_BUTTON_RIGHT);
            hands.press(WorldEditor::UNDO);
            hands.press(WorldEditor::UNDO);
            hands.press(WorldEditor::LIST_ROW);
            expect(roads.size() == 1 && editor.selection().road == std::size_t(0), "and it is gone again");
        }
        hands.press(WorldEditor::ROAD_RACE);
        expect(roads[0].is_race && editor.message().empty(), "for races");
        const RoadLook look = roads[0].look;
        const auto choose = [&](RoadLook wanted) {
            for (int i = 0; i < ROAD_LOOK_COUNT && roads[0].look != wanted; i++) {
                hands.press(WorldEditor::ROAD_LOOK, 0.9f);
            }
        };
        choose(RoadLook::PAINTED);
        hands.go(0.2);
        hands.picture("painted");
        hands.press(WorldEditor::ROAD_MIDDLE, 0.8f);
        hands.press(WorldEditor::ROAD_MIDDLE, 0.8f);
        expect(roads[0].middle == MiddleLine::DOUBLE, "in its own colors, with a double line");
        choose(look);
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
        const RoadPoint lifted = roads[0].points[2];
        const SDL_FPoint point_grip = hands.seenAt(RR_vec3Add(lifted.position, {0, 0, lifted.lift})), point_foot = hands.seenAt(lifted.position);
        hands.down(point_grip);
        for (int i = 1; i <= 10; i++) {
            hands.moveTo({point_grip.x + static_cast<float>(i) * 8, point_grip.y});
            hands.go(0.1);  // the road is built anew under it
        }
        hands.mouse({point_grip.x + 80, point_grip.y}, SDL_EVENT_MOUSE_BUTTON_UP, SDL_BUTTON_LEFT);
        const SDL_FPoint point_now = hands.seenAt(roads[0].points[2].position);
        expect(roads[0].points[2].lift == 8 && isNear(point_now.x, point_foot.x + 80, 8) && isNear(point_now.y, point_foot.y, 8), "a lifted point is dragged over the ground, not over its own road");
        hands.press(WorldEditor::UNDO);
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
        hands.press(WorldEditor::ROAD_WIDTH, 0.8f);
        hands.press(WorldEditor::BACK);
        expect(!editor.isDone(), "it asks before anything is lost");
        hands.press(WorldEditor::SAVE);
        expect(std::filesystem::exists(mods / "my_world" / "world.json") && std::filesystem::exists(mods / "my_world" / "mod.json"), "saved as a mod");
        hands.press(WorldEditor::BACK);
        expect(editor.isDone(), "Back ends it");
    }
    expect(drawing.assets.world.added == 0 && drawing.roads.empty() && checksumOf(raceContent(drawing.assets)) == before, "afterwards the world is the original's");
    {
        EditorHands hands(drawing, settings, mods, folder + "/world_");
        const WorldFile& world = hands.editor.document().world();
        expect(hands.editor.document().mod() == "my_world" && world.props.size() == 2 && world.roads.size() == 1 && world.zones.size() == 1, "it is there again");
    }
}

// A road with lamps, and a race: clicks along a road, and everything else in its window.
inline void testRaceWindow(Drawing& drawing, const Settings& settings, const std::filesystem::path& mods, const std::string& folder) {
    std::filesystem::remove_all(mods);
    std::filesystem::create_directories(mods);
    EditorHands hands(drawing, settings, mods, folder + "/race_");
    WorldEditor& editor = hands.editor;
    const auto& world = editor.document().world();
    const std::shared_ptr<const TrackPath> path = raceContent(drawing.assets).tracks.find(*TextId::parse("base:track_milk_run"))->path;
    const auto placeAt = [&](float dist) {
        int node = 0;
        float t = 0;
        RR_pathPlaceAt(*path, dist, 0, node, t);
        const Vec2f middle = RR_bezier2Point(path->nodeCurve(node), t);
        const std::optional<GroundSample> ground = groundNear(drawing.assets.world, middle.x, middle.y, 0);
        return Vec3f{middle.x, middle.y, ground ? ground->height : 0};
    };
    const auto clickAt = [&](const Vec3f& place) {
        editor.camera().lookFrom(place, 120, 0.4f, -1.2f);
        hands.go(0.1);
        hands.click(hands.seenAt(place));
    };

    hands.press(WorldEditor::TAB_RACES);
    hands.press(WorldEditor::NEW_RACE);
    hands.go(0.1);
    expect(world.races.size() == 1 && editor.selection().race == std::size_t(0) && !editor.route().track, "a new race has a window of its own, and no way yet");
    hands.picture("window_new");
    constexpr float LENGTH = 2400;
    for (const float part : {0.02f, 0.35f, 0.7f, 1.0f}) {
        clickAt(placeAt(LENGTH * part));
    }
    hands.go(0.1);
    const WorldRace& race = world.races[0];
    expect(race.points.size() == 4 && editor.route().track && std::abs(editor.route().length - LENGTH * 0.98f) < 100, std::format("four clicks along the roads make a race of {:.0f} m", editor.route().length).c_str());
    hands.picture("window");
    hands.picture("window_4x3", 1024, 768);
    editor.camera().lookFrom(placeAt(LENGTH / 2), 1500, 0.4f, -1.0f);
    hands.go(0.1);
    hands.picture("way");

    hands.press(WorldEditor::RACE_NAME);
    for (int i = 0; i < 30; i++) {
        hands.key(SDLK_BACKSPACE);
    }
    hands.type("Night Shift");
    hands.key(SDLK_RETURN);
    expect(world.races[0].name == "Night Shift", "it gets a name");
    const auto next = [&](int id, int times = 1, float across = 0.9f) {
        for (int i = 0; i < times; i++) {
            hands.press(id, across);
        }
    };
    next(WorldEditor::RACE_BIG_GAME);
    next(WorldEditor::RACE_LEVEL);
    expect(world.races[0].in_big_game && world.races[0].level == 2 && world.races[0].ridersLevel() == 2, "for the Big Game, on level 2 and with its bikes");
    next(WorldEditor::RACE_LEVEL, 4);
    next(WorldEditor::RACE_BIKE_LEVEL, 3);
    expect(world.races[0].isCustomLevel() && world.races[0].ridersLevel() == 3, "above level 5 it is a custom one, here with bikes of level 3");
    next(WorldEditor::RACE_RIDERS, 4);
    next(WorldEditor::RACE_AGGRESSION, 4);
    next(WorldEditor::RACE_POLICE, 3);
    next(WorldEditor::RACE_PEOPLE, 3);
    next(WorldEditor::RACE_VEHICLES, 1);
    next(WorldEditor::RACE_WEATHER, 3);
    next(WorldEditor::RACE_TIME, 1, 0.1f);
    const WorldRace& set = world.races[0];
    expect(set.riders == 4 && set.aggression == 2 && set.police == 2 && set.people_per_km == 2.5f && set.vehicles_per_km == 0.0f && set.weather && set.sun_height, "riders, their aggression, police, people, traffic, weather and time");
    hands.go(0.1);
    hands.picture("window_set");
    hands.press(WorldEditor::RACE_UNDO);
    expect(!world.races[0].sun_height, "undo");
    hands.press(WorldEditor::RACE_REDO);
    // Another circuit, and away with it.
    hands.press(WorldEditor::RACE_CIRCUIT);
    hands.go(0.1);
    expect(world.races[0].is_circuit && editor.route().track, "the same points are a circuit too");
    hands.press(WorldEditor::RACE_CIRCUIT);
    // A gamepad gets there too.
    hands.padButton(SDL_GAMEPAD_BUTTON_DPAD_DOWN);
    hands.go(0.1);
    hands.picture("window_gamepad");
    hands.press(WorldEditor::RACE_CLOSE);
    hands.go(0.1);
    expect(!editor.selection().race && world.races.size() == 1, "closed, it is in the list");
    hands.press(WorldEditor::LIST_ROW);
    hands.go(0.1);
    expect(editor.selection().race == std::size_t(0), "where a click opens it again");
    hands.press(WorldEditor::RACE_CLOSE);

    // Lamps along a new road.
    hands.press(WorldEditor::TAB_ROADS);
    hands.press(WorldEditor::NEW_ROAD);
    const Vec3f beside = placeAt(300);
    editor.camera().lookFrom(beside, 500, 0.4f, -1.0f);
    hands.go(0.1);
    for (const SDL_FPoint at : {SDL_FPoint{700, 300}, {1000, 500}, {1300, 700}}) {
        hands.click(at);
    }
    hands.click({1300, 400}, SDL_BUTTON_RIGHT);
    hands.go(0.2);
    const auto things = [&] { return editor.frame().views.front().scene->instances.size(); };
    const std::size_t without = things();
    hands.press(WorldEditor::ROAD_LAMPS, 0.9f);
    hands.go(0.2);
    expect(world.roads.size() == 1 && world.roads[0].lamps && things() > without + 5, std::format("a road can have street lamps: {} things and {}", without, things()).c_str());
    hands.press(WorldEditor::LAMP_SIDES, 0.9f);
    hands.go(0.2);
    hands.picture("lamps");
    hands.press(WorldEditor::ROAD_LAMPS, 0.1f);
    hands.go(0.2);
    expect(!world.roads[0].lamps && things() == without, "and none again");
    hands.press(WorldEditor::UNDO);
    hands.press(WorldEditor::SAVE);
    expect(std::filesystem::exists(mods / "my_world" / "world.json"), "saved");
}

// What Windows sends when somebody uses the mouse and the keys: SDL makes its events of it, with the real state of the keys.
#ifdef _WIN32
class RealMouse {
public:
    explicit RealMouse(EditorHands& hands) : m_hands(hands) {
        m_window = hands.editor.window().window();
        m_handle = static_cast<HWND>(SDL_GetPointerProperty(SDL_GetWindowProperties(m_window), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr));
        s_usual = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(m_handle, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&receive)));
    }
    ~RealMouse() { SetWindowLongPtrW(m_handle, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(s_usual)); }
    RealMouse(const RealMouse&) = delete;
    RealMouse& operator=(const RealMouse&) = delete;

    void send(UINT message, SDL_FPoint at, WPARAM buttons) {
        int height = 0;
        SDL_GetWindowSize(m_window, nullptr, &height);
        const float scale = static_cast<float>(height) / 1080;
        PostMessageW(m_handle, message, buttons, MAKELPARAM(std::lround(at.x * scale), std::lround(at.y * scale)));
    }
    // SDL sees that the real key isn't down and lets go of it by itself, once it has read all messages.
    void clickWithShift(SDL_FPoint at, bool is_right) {
        PostMessageW(m_handle, WM_KEYDOWN, VK_SHIFT, (static_cast<LPARAM>(is_right ? 0x36 : 0x2A) << 16) | 1);
        click(at, MK_SHIFT);
    }
    // `is_slow`: a picture is drawn after every step; else all of it comes at once.
    void drag(SDL_FPoint from, SDL_FPoint to, bool is_slow, WPARAM keys = 0) {
        constexpr int STEPS = 12;
        send(WM_MOUSEMOVE, from, keys);
        send(WM_LBUTTONDOWN, from, keys | MK_LBUTTON);
        for (int i = 1; i <= STEPS; i++) {
            const float part = static_cast<float>(i) / STEPS;
            send(WM_MOUSEMOVE, {from.x + (to.x - from.x) * part, from.y + (to.y - from.y) * part}, keys | MK_LBUTTON);
            if (is_slow) {
                take();
            }
        }
        send(WM_LBUTTONUP, to, keys);
        take();
    }
    void click(SDL_FPoint at, WPARAM keys = 0) { drag(at, at, false, keys); }
    void take() {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            m_hands.editor.handleEvent(event);
        }
        m_hands.go(0.02);
    }

private:
    // The computer's own mouse is somewhere else, so Windows would say after each step that it has left the window.
    static LRESULT CALLBACK receive(HWND window, UINT message, WPARAM first, LPARAM second) {
        return message == WM_MOUSELEAVE ? 0 : CallWindowProcW(s_usual, window, message, first, second);
    }

    static inline WNDPROC s_usual = nullptr;
    EditorHands& m_hands;
    SDL_Window* m_window = nullptr;
    HWND m_handle = nullptr;
};

inline void testRealMouse(EditorHands& hands, const Vec3f& place, float heading) {
    WorldEditor& editor = hands.editor;
    const auto& props = editor.document().world().props;
    RealMouse mouse(hands);
    for (const SDL_Point size : {SDL_Point{3840, 2043}, SDL_Point{1280, 720}, SDL_Point{1024, 768}}) {
        SDL_SetWindowSize(editor.window().window(), size.x, size.y);
        SDL_SyncWindow(editor.window().window());
        mouse.take();
        int width = 0, height = 0;
        SDL_GetWindowSize(editor.window().window(), &width, &height);
        const std::string name = std::format("{}x{} ({}x{}, scale {})", size.x, size.y, width, height, SDL_GetWindowDisplayScale(editor.window().window()));
        for (const bool is_slow : {true, false}) {
            hands.press(WorldEditor::ALL);
            hands.press(WorldEditor::DELETE_IT);
            hands.press(WorldEditor::TAB_PROPS);
            hands.press(WorldEditor::TAB_LIGHTS);
            editor.camera().lookFrom(place, 45, heading, -0.5f);
            hands.go(0.1);
            const SDL_FPoint middle = hands.seenAt(place), beside = {middle.x + 120, middle.y + 60};
            mouse.drag(hands.middleOfControl(WorldEditor::LIST_ROW + 2), middle, is_slow);
            expect(props.size() == 1, std::format("{}: from the list, {}", name, is_slow ? "slowly" : "at once").c_str());
            if (props.empty()) {
                continue;
            }
            const Vec3f before = props[0].position;
            const SDL_FPoint body = hands.seenAt(RR_vec3Add(before, {0, 0, 0.5f}));
            mouse.drag(body, {body.x - 100, body.y + 50}, is_slow);
            expect(RR_vec3Distance(props[0].position, before) > 1, std::format("{}: in the world", name).c_str());
            for (const bool is_right : {false, true}) {
                const std::size_t count = props.size();
                for (int i = 0; i < 3; i++) {
                    mouse.clickWithShift({beside.x + static_cast<float>(i) * 60, beside.y + (is_right ? 80.0f : 0.0f)}, is_right);
                }
                expect(props.size() == count + 3 && !editor.selection().isEmpty(), std::format("{}: three more with the {} Shift key", name, is_right ? "right" : "left").c_str());
            }
            mouse.click({beside.x + 200, beside.y + 160});
            expect(props.size() == 7 && editor.selection().isEmpty(), "and without it a click on the ground selects nothing");
        }
        hands.press(WorldEditor::TAB_PROPS);
        hands.picture(std::format("size{}", size.x), size.x, size.y);
    }
}
#else
inline void testRealMouse(EditorHands&, const Vec3f&, float) {}
#endif

// Dragging, and one more of the same with Shift: with events of its own, and on Windows with the messages that a real mouse
// and keyboard send to the window.
inline void testEditorMouse(Drawing& drawing, const Settings& settings, const std::filesystem::path& mods, const std::string& folder) {
    std::filesystem::remove_all(mods);
    std::filesystem::create_directories(mods);
    EditorHands hands(drawing, settings, mods, folder + "/world_mouse_");
    WorldEditor& editor = hands.editor;
    const auto& world = editor.document().world();
    const auto& props = world.props;
    const TrackPlace track = drawing.assets.tracks.find(*TextId::parse("base:track_downtown"))->start;
    const std::optional<GroundSample> ground = groundNear(drawing.assets.world, track.x, track.y, 0);
    const Vec3f place = {track.x, track.y, ground ? ground->height : 0};
    const auto look = [&](float distance, float pitch) {
        editor.camera().lookFrom(place, distance, track.heading + 0.5f, pitch);
        hands.go(0.1);
    };
    const auto apart = [](SDL_FPoint a, SDL_FPoint b) { return std::hypot(a.x - b.x, a.y - b.y); };
    const auto firstRow = [&] { return hands.middleOfControl(WorldEditor::LIST_ROW); };
    const auto by = [](SDL_FPoint at, float x, float y) { return SDL_FPoint{at.x + x, at.y + y}; };
    const auto shift = [&](SDL_Keycode key, bool is_down) { hands.key(key, SDL_SCANCODE_UNKNOWN, is_down ? SDL_KMOD_SHIFT : SDL_KMOD_NONE, is_down); };
    look(45, -0.5f);

    // The search on one page tells of the other.
    const auto rows = [&] { return std::ranges::count_if(editor.controls(), [](const WorldEditor::Control& control) { return control.id >= WorldEditor::LIST_ROW; }); };
    hands.press(WorldEditor::SEARCH);
    hands.type("street lamp");
    expect(rows() == 0, "no lamp is on the page Props");
    hands.go(0.1);
    hands.picture("search");
    hands.press(WorldEditor::OTHER_PAGE);
    expect(rows() == 9, "but one click away are all nine");
    hands.press(WorldEditor::SEARCH);
    expect(rows() == 9, "where the search stays on the page");

    // From the list into the world, turned and scaled, and more of it with Shift.
    const SDL_FPoint middle = hands.seenAt(place);
    hands.drag(firstRow(), middle);
    expect(props.size() == 1, "a lamp from the list");
    if (props.empty()) {
        return;
    }
    for (const SDL_Keycode key : {SDLK_R, SDLK_3, SDLK_0, SDLK_RETURN, SDLK_S, SDLK_2, SDLK_RETURN}) {
        hands.key(key);
    }
    shift(SDLK_LSHIFT, true);
    hands.moveTo(by(middle, 150, 60));
    hands.go(0.1);
    hands.picture("one_more");
    const auto things = [&] { return editor.frame().views.front().scene->instances.size(); };
    const std::size_t with_one_more = things();
    hands.key(SDLK_F, SDL_SCANCODE_F, SDL_KMOD_SHIFT);
    expect(editor.isFlying() && things() < with_one_more, "which isn't shown while Shift makes him fly faster");
    hands.key(SDLK_F, SDL_SCANCODE_F, SDL_KMOD_SHIFT);
    look(45, -0.5f);
    hands.click(by(middle, 150, 60));
    shift(SDLK_LSHIFT, false);
    shift(SDLK_RSHIFT, true);
    hands.click(by(middle, 300, 60));
    hands.click(by(middle, 300, 60));
    expect(props.size() == 3 && editor.selection().props == std::set<std::size_t>{2}, "Shift and a click place another one, but not two at one place");
    expect(props.back().model == props[0].model && props.back().turn.z == 30 && props.back().scale.z == 2, "which is turned and scaled as the first");
    hands.click(hands.seenAt(RR_vec3Add(props[0].position, {0, 0, 3})));
    expect(props.size() == 3 && editor.selection().props == std::set<std::size_t>{0, 2}, "on another prop they add it to the selection");
    shift(SDLK_RSHIFT, false);

    // Dragging in the world. The foot goes where the mouse goes, all that is selected moves, and it is one step for undo.
    const Vec3f first = props[0].position, last = props[2].position;
    const SDL_FPoint grip = hands.seenAt(RR_vec3Add(first, {0, 0, 3})), foot = hands.seenAt(first);
    hands.down(grip);
    hands.moveTo(by(grip, 3, 0));
    hands.mouse(by(grip, 3, 0), SDL_EVENT_MOUSE_BUTTON_UP, SDL_BUTTON_LEFT);
    expect(RR_vec3Distance(props[0].position, first) == 0 && editor.selection().props == std::set<std::size_t>{0}, "a hand that shakes only clicks");
    hands.down(grip);
    hands.moveTo(by(grip, 6, 0));
    expect(apart(hands.seenAt(props[0].position), by(foot, 6, 0)) < 3, "nothing jumps when it starts");
    hands.moveTo(by(grip, -160, 90));
    hands.go(0.1);
    hands.picture("drag");
    hands.mouse(by(grip, -160, 90), SDL_EVENT_MOUSE_BUTTON_UP, SDL_BUTTON_LEFT);
    expect(apart(hands.seenAt(props[0].position), by(foot, -160, 90)) < 6, "it is where the mouse let go of it");
    hands.key(SDLK_Z, SDL_SCANCODE_Z, SDL_KMOD_LCTRL);
    expect(RR_vec3Distance(props[0].position, first) == 0 && props.size() == 3, "one step for undo");
    hands.down(grip);
    hands.moveTo(by(grip, 100, 50));
    hands.key(SDLK_ESCAPE);
    hands.mouse(by(grip, 100, 50), SDL_EVENT_MOUSE_BUTTON_UP, SDL_BUTTON_LEFT);
    expect(RR_vec3Distance(props[0].position, first) == 0 && !editor.isDone(), "Esc puts it back");
    hands.down(grip);
    hands.moveTo(by(grip, 100, 50));
    hands.click(by(grip, 100, 50), SDL_BUTTON_RIGHT);
    hands.mouse(by(grip, 100, 50), SDL_EVENT_MOUSE_BUTTON_UP, SDL_BUTTON_LEFT);
    expect(RR_vec3Distance(props[0].position, first) == 0, "and so does the right button");
    hands.down(grip);
    hands.moveTo(by(grip, 100, 50));
    hands.key(SDLK_A);
    expect(editor.selection().props == std::set<std::size_t>{0}, "other keys wait until the button is up");
    hands.key(SDLK_Z, SDL_SCANCODE_Z, SDL_KMOD_LCTRL);
    hands.mouse(by(grip, 100, 50), SDL_EVENT_MOUSE_BUTTON_UP, SDL_BUTTON_LEFT);
    expect(RR_vec3Distance(props[0].position, first) == 0 && props.size() == 3, "Ctrl + Z undoes only the dragging");
    hands.down(grip);
    hands.moveTo(by(grip, 100, 50));
    SDL_Event leaving = {};
    leaving.type = SDL_EVENT_WINDOW_FOCUS_LOST;
    editor.handleEvent(leaving);
    const Vec3f left_at = props[0].position;
    hands.moveTo(by(grip, 200, 50));
    expect(RR_vec3Distance(left_at, first) > 1 && RR_vec3Distance(props[0].position, left_at) == 0, "it stays where it was when the window is left");
    hands.press(WorldEditor::UNDO);
    hands.drag(firstRow(), {middle.x, 1200});
    expect(props.size() == 3, "nothing is dropped outside of the window");
    hands.key(SDLK_ESCAPE);
    hands.press(WorldEditor::ALL);
    hands.drag(grip, by(grip, -60, 120));
    expect(RR_vec3Distance(RR_vec3Sub(props[0].position, first), RR_vec3Sub(props[2].position, last)) < 1 && RR_vec3Distance(props[2].position, last) > 1, "all of them together");
    hands.press(WorldEditor::UNDO);
    SDL_SetModState(SDL_KMOD_LCTRL);
    hands.drag(grip, by(grip, -100, 90));
    SDL_SetModState(SDL_KMOD_NONE);
    const float along = std::abs(props[0].position.x - first.x);
    expect(along > 0.5f && isNear(along, std::round(along), 0.01f), "with Ctrl in whole metres");
    hands.press(WorldEditor::UNDO);
    for (const auto& [distance, pitch] : {std::pair(20.0f, -1.5f), std::pair(400.0f, -0.5f), std::pair(120.0f, -0.12f)}) {
        editor.camera().lookFrom(place, distance, track.heading, pitch);
        hands.go(0.1);
        hands.press(WorldEditor::NONE);
        const SDL_FPoint now = hands.seenAt(props[0].position), body = hands.seenAt(RR_vec3Add(props[0].position, {0, 0, 1}));
        hands.drag(body, by(body, 60, 25));
        const bool follows = apart(hands.seenAt(props[0].position), by(now, 60, 25)) < 8;
        expect(follows, std::format("it follows the ground from {} metres, {} steep", distance, pitch).c_str());
        if (editor.document().world().props[0].position.x != first.x) {
            hands.press(WorldEditor::UNDO);
        }
    }

    // A frame around all of them.
    look(45, -0.5f);
    hands.press(WorldEditor::NONE);
    hands.down({460, 60});
    hands.moveTo({1000, 500});
    hands.moveTo({1900, 900});
    hands.go(0.1);
    hands.picture("frame");
    hands.mouse({1900, 900}, SDL_EVENT_MOUSE_BUTTON_UP, SDL_BUTTON_LEFT);
    expect(editor.selection().props.size() == 3, "a frame selects what is in it");

    // A gamepad: A held on a thing drags it, and with LB it places another one.
    editor.camera().lookFrom(RR_vec3Add(props[0].position, {0, 0, 3}), 40, track.heading + 0.5f, -0.5f);
    hands.stick(SDL_GAMEPAD_AXIS_LEFTX, 20000);
    hands.stick(SDL_GAMEPAD_AXIS_LEFTX, 0);
    hands.go(0.1);
    hands.padButton(SDL_GAMEPAD_BUTTON_SOUTH, true);
    hands.go(0.4);
    hands.stick(SDL_GAMEPAD_AXIS_LEFTX, 20000);
    hands.go(0.3);
    hands.stick(SDL_GAMEPAD_AXIS_LEFTX, 0);
    hands.picture("gamepad_drag");
    hands.padButton(SDL_GAMEPAD_BUTTON_SOUTH, false);
    expect(RR_vec3Distance(props[0].position, first) > 1, "the gamepad drags too");
    hands.press(WorldEditor::UNDO);
    hands.press(WorldEditor::NONE);
    hands.go(0.1);
    hands.stick(SDL_GAMEPAD_AXIS_LEFTX, 20000);
    hands.stick(SDL_GAMEPAD_AXIS_LEFTX, 0);
    hands.go(0.1);
    hands.padButton(SDL_GAMEPAD_BUTTON_SOUTH);
    editor.camera().look(120, 100);
    hands.padButton(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, true);
    hands.go(0.1);
    hands.padButton(SDL_GAMEPAD_BUTTON_SOUTH);
    hands.picture("gamepad_more");
    hands.padButton(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, false);
    expect(props.size() == 4 && rows() == 9, "and places one more, on the same page");
    hands.press(WorldEditor::UNDO);
    expect(props.size() == 3, "which undo takes back");

    // A thing of the original: it can't be dragged, but Shift and a click make one like it.
    const auto tree = std::ranges::find_if(drawing.assets.world.object_kinds, [](const ObjectKind& kind) { return kind.model.text() == "base:model_street_lamp_arm_1"; });
    for (const WorldCell& cell : drawing.assets.world.cells) {
        const auto item = std::ranges::find_if(cell.scenery, [&](const SceneryItem& one) { return one.is_here && tree != drawing.assets.world.object_kinds.end() && one.model == tree->model; });
        if (item == cell.scenery.end()) {
            continue;
        }
        editor.camera().lookFrom(RR_vec3Add(item->position, {0, 0, 2}), 25, 0.6f, -0.5f);
        hands.go(0.2);
        const SDL_FPoint at = hands.seenAt(RR_vec3Add(item->position, {0, 0, 1.5f}));
        hands.drag(at, by(at, 80, 40));
        if (editor.original() == nullptr) {
            continue;  // something stands before it
        }
        expect(!editor.message().empty() && props.size() == 3, "the original's own can't be dragged, and it says so");
        shift(SDLK_LSHIFT, true);
        hands.click(by(at, 100, 120));
        shift(SDLK_LSHIFT, false);
        expect(props.size() == 4 && props.back().model == item->model, "but one like it can be placed");
        hands.go(0.1);
        hands.picture("like_original");
        break;
    }
    testRealMouse(hands, place, track.heading + 0.5f);
}
