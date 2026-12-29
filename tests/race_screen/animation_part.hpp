// The part "animation" of ride_test: the Animation Maker as somebody uses it, with mouse, keys and a gamepad. It leaves mods
// with what has been made.
#pragma once

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <string>

#include "animation_maker/animation_maker.hpp"
#include "editor_hands.hpp"
#include "game/race/race_content.hpp"
#include "net/world_parts.hpp"

inline void testAnimationMaker(Drawing& drawing, const Settings& settings, const std::filesystem::path& mods, const std::string& folder) {
    using Maker = AnimationMaker;
    constexpr std::size_t RIGHT_ARM = 3, RIGHT_FOREARM = 4, HEAD = 6;
    std::filesystem::remove_all(mods);
    std::filesystem::create_directories(mods);
    const std::string pictures = folder + "/maker-";
    const auto degrees = [](const Vec3f& turn) { return RR_vec3Length(turn); };
    {
        HandsOf<Maker> hands(drawing, settings, mods, pictures);
        Maker& maker = hands.editor;
        const auto& movement = [&]() -> const AnimationFile& { return maker.document().animation(); };
        expect(maker.hasWindow() && !maker.isDone() && movement().keys.empty(), "the Animation Maker opens with nothing");
        hands.go(0.2);
        hands.picture("first");
        hands.press(Maker::SAVE);
        expect(!maker.message().empty() && std::filesystem::is_empty(mods), "nothing isn't saved");

        // Whatever is seen of the arm, a click on it chooses it.
        const auto clickBone = [&](std::size_t bone) {
            for (const PosedBody::Face& face : maker.body().faces()) {
                const Vec3f middle = RR_vec3Scale(RR_vec3Add(face.corners[0], RR_vec3Add(face.corners[1], face.corners[2])), 1.0f / 3);
                const std::optional<SDL_FPoint> at = maker.camera().onScreen(middle);
                const float from_joint = at ? std::hypot(at->x - hands.seenAt(maker.jointOf(maker.bone())).x, at->y - hands.seenAt(maker.jointOf(maker.bone())).y) : 0;
                if (face.bone == bone && at && std::abs(from_joint - 95) > 20 && maker.body().boneAt(maker.camera().rayThrough(*at)) == bone) {
                    hands.click(*at);
                    if (maker.bone() == bone) {
                        return true;
                    }
                }
            }
            return false;
        };
        maker.camera().lookFrom({0.7f, 0, 0.9f}, 3.0f, 2.4f, -0.15f);  // from his right
        hands.go(0.1);
        expect(clickBone(RIGHT_FOREARM) && clickBone(RIGHT_ARM), "a click on the body chooses the part");
        // Around with a ring, half way through.
        hands.press(Maker::ADD_KEY);
        hands.click(maker.placeOnTimeline(0.5f));
        expect(movement().keys.size() == 1 && std::abs(maker.time() - 0.5f) < 0.01f, "a click on the timeline goes there");
        hands.go(0.1);
        hands.picture("rings");
        for (int side = 0; side < 360 && movement().keys.size() == 1; side += 20) {  // wherever its front is
            hands.drag(maker.placeOnRing(Maker::Axis::Y, static_cast<float>(side)), maker.placeOnRing(Maker::Axis::Y, static_cast<float>(side + 60)));
        }
        hands.go(0.1);
        expect(movement().keys.size() == 2 && movement().keys[1].turns[RIGHT_ARM] && degrees(*movement().keys[1].turns[RIGHT_ARM]) > 20, "a ring turns it, which makes a key");
        hands.press(Maker::UNDO);
        expect(movement().keys.size() == 1, "undone");
        hands.press(Maker::REDO);
        // As in Blender.
        hands.press(Maker::RESET);
        hands.moveTo({1200, 400});
        hands.key(SDLK_R);
        hands.key(SDLK_Y);
        for (const SDL_Keycode digit : {SDLK_MINUS, SDLK_9, SDLK_0}) {
            hands.key(digit);
        }
        hands.go(0.1);
        hands.picture("typing");
        hands.key(SDLK_RETURN);
        expect(std::abs(movement().keys[1].turns[RIGHT_ARM]->y + 90) < 0.1f, "R Y -90 turns it by just that");
        // The key goes elsewhere, a copy of the first one behind it.
        hands.drag(maker.placeOnTimeline(0.5f), maker.placeOnTimeline(0.4f));
        expect(movement().keys.size() == 2 && std::abs(movement().keys[1].at - 0.4f) < 0.01f, "a key is dragged");
        hands.click(maker.placeOnTimeline(0));
        hands.key(SDLK_C, SDL_SCANCODE_UNKNOWN, SDL_KMOD_LCTRL);
        hands.click(maker.placeOnTimeline(0.8f));
        hands.press(Maker::PASTE_KEY);
        expect(movement().keys.size() == 3 && RR_vec3Distance(*movement().keys[2].turns[RIGHT_ARM], *movement().keys[0].turns[RIGHT_ARM]) < 0.1f, "and one is copied");
        hands.key(SDLK_SPACE);
        const Vec3f before = maker.jointOf(RIGHT_FOREARM);
        hands.go(0.3);
        expect(maker.isPlaying() && RR_vec3Distance(maker.jointOf(RIGHT_FOREARM), before) > 0.03f, "it plays");
        hands.go(0.1);
        hands.picture("playing");
        hands.key(SDLK_F);
        hands.go(1.3);
        hands.picture("riding");
        hands.key(SDLK_F);
        hands.key(SDLK_SPACE);
        hands.key(SDLK_M);
        expect(movement().keys[1].turns[1] && !movement().keys[1].turns[RIGHT_ARM], "mirrored it is the other arm");
        hands.key(SDLK_M);

        // The whole body, with its arrows, and then not.
        hands.press(Maker::LIST_ROW);
        hands.key(SDLK_G);
        hands.key(SDLK_Z);
        hands.moveTo({1200, 400});
        hands.moveTo({1200, 300});
        hands.click({1200, 300}, SDL_BUTTON_RIGHT);
        expect(!maker.isBusy() && std::ranges::none_of(movement().keys, [](const AnimationFile::Key& key) { return key.move.has_value(); }), "a right click takes it back");
        hands.go(0.1);
        hands.picture("torso");

        // The gamepad alone: another part of the body.
        for (int i = 0; i < 30 && maker.bone() != HEAD; i++) {
            hands.padButton(SDL_GAMEPAD_BUTTON_DPAD_DOWN);
            hands.padButton(SDL_GAMEPAD_BUTTON_SOUTH);
        }
        expect(maker.bone() == HEAD, "the d-pad goes to the head");
        const float time = maker.time();
        hands.stick(SDL_GAMEPAD_AXIS_LEFTX, -32000);
        hands.go(0.5);
        hands.stick(SDL_GAMEPAD_AXIS_LEFTX, 0);
        hands.go(0.1);
        expect(maker.time() < time - 0.2f, "the stick goes through the time");
        hands.padButton(SDL_GAMEPAD_BUTTON_WEST);
        hands.padButton(SDL_GAMEPAD_BUTTON_NORTH);
        hands.padButton(SDL_GAMEPAD_BUTTON_NORTH);
        hands.stick(SDL_GAMEPAD_AXIS_LEFTX, 32000);
        hands.go(0.3);
        hands.picture("gamepad");
        hands.stick(SDL_GAMEPAD_AXIS_LEFTX, 0);
        hands.padButton(SDL_GAMEPAD_BUTTON_SOUTH);
        hands.go(0.1);
        expect(std::ranges::any_of(movement().keys, [&](const AnimationFile::Key& key) { return key.turns[HEAD] && std::abs(key.turns[HEAD]->z) > 10; }), "and turns the head");

        // Saving.
        hands.key(SDLK_ESCAPE);
        hands.key(SDLK_ESCAPE);
        expect(!maker.isDone(), "Esc loses nothing");
        hands.press(Maker::USE, 0.8f);
        // A name with the gamepad: movement, movemenu, movemenua, movemenu_, movemenu9.
        hands.press(Maker::NAME);
        for (const SDL_GamepadButton button : {SDL_GAMEPAD_BUTTON_DPAD_DOWN, SDL_GAMEPAD_BUTTON_DPAD_RIGHT, SDL_GAMEPAD_BUTTON_DPAD_UP, SDL_GAMEPAD_BUTTON_DPAD_UP}) {
            hands.padButton(button);
        }
        hands.go(0.1);
        hands.picture("letters");
        hands.padButton(SDL_GAMEPAD_BUTTON_SOUTH);
        expect(maker.document().name() == "movemenu9", "the gamepad writes a name");
        hands.press(Maker::NAME);
        hands.padButton(SDL_GAMEPAD_BUTTON_DPAD_LEFT);
        hands.padButton(SDL_GAMEPAD_BUTTON_EAST);
        expect(maker.document().name() == "movemenu9" && !maker.isDone(), "and B takes it back");
        hands.press(Maker::NAME);
        for (int i = 0; i < 12; i++) {
            hands.key(SDLK_BACKSPACE);
        }
        hands.type("Big Wave");
        hands.key(SDLK_RETURN);
        hands.padButton(SDL_GAMEPAD_BUTTON_START);
        expect(maker.document().isSaved() && std::filesystem::exists(mods / "my_animations" / "anims" / "anim_big_wave.json"), "saved in a mod");
        hands.go(0.1);
        for (const auto& [name, width, height] : {std::tuple{"small", 1024, 768}, {"middle", 1280, 720}, {"large", 3840, 2160}}) {
            hands.picture(name, width, height);
        }

        // From one of the game's, for a cruiser.
        hands.press(Maker::NEW);
        hands.press(Maker::FIGURE, 0.8f);
        hands.press(Maker::TAB_START_FROM);
        hands.go(0.1);
        hands.press(Maker::LIST_ROW + 3);
        hands.click(maker.placeOnTimeline(movement().seconds / 2));
        hands.go(0.1);
        hands.picture("cruiser");
        hands.picture("cruiser-small", 1024, 768);
        expect(figureOf(movement().from) == FigureKind::CRUISER, "one of a cruiser's");
        hands.press(Maker::NEW);
        expect(!movement().from.empty(), "it asks before anything is lost");
        hands.press(Maker::NEW);
        expect(movement().from.empty(), "and then loses it");
        // On foot.
        hands.press(Maker::FIGURE, 0.8f);
        hands.press(Maker::LIST_ROW + 1);
        hands.press(Maker::TAB_BONES);
        hands.press(Maker::LIST_ROW + 1);
        hands.press(Maker::TURN_X, 0.8f);
        hands.go(0.1);
        hands.picture("foot");
        hands.press(Maker::SAVE);
        hands.go(0.1);
        hands.press(Maker::TAB_OPEN);
        hands.go(0.1);
        hands.picture("open");
        hands.press(Maker::BACK);
        expect(maker.isDone(), "Back ends it");
    }
    {
        HandsOf<Maker> hands(drawing, settings, mods, pictures);
        hands.go(0.1);
        hands.press(Maker::TAB_OPEN);
        hands.pressRow("my_animations: big_wave");
        expect(hands.editor.document().animation().keys.size() >= 3 && hands.editor.document().use() == MovementUse::TAUNTS, "it is opened again");
    }
}
