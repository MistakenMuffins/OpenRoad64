// Rides races in real windows and drives them like players, with SDL's events and a clock of its own, so that every run
// is the same however fast the PC is. Start it only on a desktop that nobody looks at. The pictures show the original's
// art, so they stay on your own PC.
//
//     ride_test ROM FOLDER [RACES|smooth|feel|rides|ui|hud|worn|rumble|sound|listen]     FOLDER gets the output and pictures; RACES: how many to start for the memory test;
//                                             smooth: only whether the pictures move evenly
//                                             feel: only how the race follows the players' hands
//                                             ui: only what scripts draw and hear
//                                             hud: only the base game's HUD: beside the original's, in windows of all shapes, in whole races
//                                             worn: only hats, plates and the like
//                                             rumble: only the players' gamepads: which ones shake, and what their buttons do
//                                             sound: only the music and the sounds of a race
//                                             listen: only writes WAV files with the sounds of a race; they are the ROM's
//                                             rides: all but the first four, so that all can run side by side
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <psapi.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <filesystem>
#include <format>
#include <fstream>
#include <numeric>
#include <set>

#include "game/things/seats.hpp"
#include "game/cars/free_cars.hpp"
#include "net/world_parts.hpp"
#include "../attachments_mod.hpp"
#include "../moving_glb.hpp"
#include "../highlights.hpp"
#include "../render/render_test_tools.hpp"
#include "../road_input.hpp"
#include "../roam_input.hpp"
#include "../wav_file.hpp"
#include "core/lang.hpp"
#include "debug/crash.hpp"
#include "debug/watchdog.hpp"
#include "assets/asset_names.hpp"
#include "assets/ride_tuning.hpp"
#include "game/riders/pick.hpp"
#include "game/cars/free_cars.hpp"
#include "game/core/angles.hpp"
#include "game/people/spawn.hpp"
#include "game/physics/bike_contacts.hpp"
#include "game/physics/collisions.hpp"
#include "game/race/police.hpp"
#include "game/race/race.hpp"
#include "game/race/race_content.hpp"
#include "game/race/race_step.hpp"
#include "game/race/rules.hpp"
#include "game/race/score.hpp"
#include "game/race/track_path.hpp"
#include "game/things/placed_lights.hpp"
#include "game/weather_kinds.hpp"
#include "game/things/moving_object.hpp"
#include "game/traffic/spawn.hpp"
#include "mods/race_scripts.hpp"
#include "program/object_files.hpp"
#include "program/languages.hpp"
#include "program/mod_models.hpp"
#include "program/mod_sounds.hpp"
#include "race_sound/sfx.hpp"
#include "race_view/running_lights.hpp"
#include "race_view/daylight.hpp"
#include "race_view/figures.hpp"
#include "race_screen/object_editor.hpp"
#include "race_screen/net_race.hpp"
#include "race_screen/replay_race.hpp"
#include "race_screen/race_screen.hpp"
#include "animation_part.hpp"
#include "world_part.hpp"
#include "replay/replay_file.hpp"
#include "worlds/map_set.hpp"

namespace fs = std::filesystem;

namespace {

struct Size {
    int width, height;
};
constexpr Size PICTURE_SIZES[] = {{1280, 720}, {1024, 768}, {1920, 1080}, {2560, 1080}, {3840, 2160}};
constexpr SDL_JoystickID PAD_1 = 501, PAD_2 = 502, PAD_3 = 503, PAD_4 = 504;  // never plugged in: only their events are made up

// Every race of this program is heard by nobody.
GameSound& silentSound() {
    static GameSound s_sound(SoundDevice::NONE);
    return s_sound;
}

TextId idOf(const char* text) { return *TextId::parse(text); }

RaceChoices choose(const char* track, int players = 1, GameMode mode = GameMode::THRASH, bool own_windows = false) {
    constexpr const char* BIKES[] = {"base:bike_dumoto_500", "base:bike_razorback_1600", "base:bike_firecracker_1300", "base:bike_scootster_125"};
    RaceChoices choices;
    choices.track = idOf(track);
    choices.mode = mode;
    choices.player_count = players;
    choices.has_own_windows = own_windows;
    choices.computer_riders.count = 0;
    choices.vehicles_per_km = 0;
    choices.people_per_km = 0;
    choices.police = PoliceChoice{};
    for (int i = 0; i < MAX_SCREEN_PLAYERS; i++) {
        choices.players[i] = {idOf(BIKES[i]), i * 6, DEVICE_AUTOMATIC, ""};
    }
    if (players > 1) {  // whatever gamepads this PC has
        choices.players[0].device = DEVICE_KEYS;
        choices.players[1].device = DEVICE_KEYS;
    }
    return choices;
}

// Texts that are drawn, for looking whether they fit.
struct ShownText {
    std::string text;
    SDL_FRect place;
};
std::vector<ShownText> s_drawn;
void onDrawnText(std::string_view text, const SDL_FRect& place) { s_drawn.push_back({std::string(text), place}); }

// A race in which a test can change what has come out of a step, for showing a certain state, and what the players do.
class StagedRace : public LocalRace {
public:
    using LocalRace::LocalRace;
    void step(std::span<const RiderInput> inputs, std::vector<RideEvent>& events) override {
        LocalRace::step(changed(inputs), events);
        set();
        addHits(events);
    }
    void redo(std::span<const RiderInput> inputs, std::vector<RideEvent>& events) override {
        LocalRace::redo(changed(inputs), events);
        set();
        addHits(events);
    }
    std::function<void(World&)> stage;
    std::function<RiderInput(const Rider&, std::size_t player)> hands;  // instead of the real input
    bool has_hits = false;  // tells of a hard hit for every player in every step
    RideEvent hit = {.kind = RideEventKind::HIT_GROUND, .strength = 2 * HARD_HIT};  // which one

private:
    void addHits(std::vector<RideEvent>& events) const {
        for (std::size_t i = 0; has_hits && i < ownRiders().size(); i++) {
            events.push_back(hit);
            events.back().rider = ownRiders()[i];
        }
    }
    std::vector<RiderInput> changed(std::span<const RiderInput> inputs) const {
        std::vector<RiderInput> result(inputs.begin(), inputs.end());
        for (std::size_t i = 0; hands && i < result.size() && i < ownRiders().size(); i++) {
            if (const Rider* const rider = world().riders.find(ownRiders()[i])) {
                result[i] = hands(*rider, i);
            }
        }
        return result;
    }
    void set() {
        if (stage) {
            stage(const_cast<World&>(world()));
        }
    }
};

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

// What the launcher gives to the menus of a race in the game.
GameUi& withLauncher(GameUi& ui, Settings& settings) {
    const auto add = [&](const char* name, UiUse use, auto run) { ui.scripts().addFunction({"settings", name, use, run}); };
    add("raceMusicVolume", UiUse::QUESTION, [&settings](const UiArgs&) { return UiValue(settings.music_volume_race); });
    add("setRaceMusicVolume", UiUse::COMMAND, [&settings](const UiArgs& args) { return settings.music_volume_race = args.whole(0, 0, 10), UiValue(); });
    add("fillsWindow", UiUse::QUESTION, [&settings](const UiArgs&) { return UiValue(settings.aspect_ratio != ASPECT_ORIGINAL); });
    add("setFillsWindow", UiUse::COMMAND, [&settings](const UiArgs& args) { return settings.aspect_ratio = args.boolean() ? 1 : 0, UiValue(); });
    ui.scripts().addFunction({"replay", "last", UiUse::QUESTION, [](const UiArgs&) { return UiValue(UiValue::Fields{{"has_crashes", true}, {"is_saved", false}}); }});
    ui.scripts().addFunction({"replay", "save", UiUse::COMMAND, [](const UiArgs&) { return UiValue(); }});
    return ui;
}

// A race with the players' hands.
class Hands {
public:
    Hands(Drawing& drawing, const RaceChoices& wanted, const std::string& folder, int pictures_per_second = 60, const fs::path& mods_folder = {}, const Controls& controls = n64Controls(),
          RaceDriver* other_race = nullptr,  // is shown instead of `race`
          std::span<const Mod> mods = {}, std::uint32_t seed = 1)
        : settings(startSettings(controls)),
          choices(wanted),
          m_drawing(drawing),
          m_folder(folder),
          m_picture_ns(SDL_NS_PER_SECOND / static_cast<Uint64>(pictures_per_second)),
          race(drawing.assets, choices, settings.bugs, seed, mods),
          ui(settings, mods_folder),
          screen(drawing, other_race != nullptr ? *other_race : race, withLauncher(ui, settings), settings, folder + "/settings.txt", choices, nullptr, silentSound()) {
        expect(screen.hasWindows() && static_cast<int>(race.ownRiders().size()) == choices.player_count, ("a race opens for " + choices.track.text()).c_str());
        go(0);
    }

    static Settings startSettings(const Controls& controls = n64Controls()) {
        Settings settings;
        settings.controls = controls;
        settings.vsync = false;
        settings.background_input = true;  // the hidden desktop's windows have no keyboard
        settings.has_debug_panel = settings.has_lights_key = true;  // off for players at first
        return settings;
    }

    void go(double seconds) {
        const Uint64 end = m_now + static_cast<Uint64>(seconds * 1e9);
        do {
            reportAlive();
            SDL_Event event;
            while (SDL_PollEvent(&event)) {
                // Windows' own, such as the size. Keys only come from us.
                if (event.type >= SDL_EVENT_WINDOW_FIRST && event.type <= SDL_EVENT_WINDOW_LAST && event.type != SDL_EVENT_WINDOW_FOCUS_LOST) {
                    screen.handleEvent(event);
                }
            }
            m_now += m_picture_ns;
            if (screen.draw(m_now) == DrawResult::LOST) {
                expect(false, "the graphics card stopped");
            }
        } while (m_now < end);
    }

    Uint64 now() const { return m_now; }
    void drawAt(Uint64 now) {
        m_now = now;
        screen.draw(m_now);
    }

    void send(SDL_Event event, std::size_t window = 0) {
        event.common.timestamp = m_now + 1;
        if (event.type == SDL_EVENT_KEY_DOWN || event.type == SDL_EVENT_KEY_UP) {
            event.key.windowID = SDL_GetWindowID(screen.windows()[window]->window());
        }
        screen.handleEvent(event);
    }
    void key(SDL_Scancode code, bool down) {
        SDL_Event event = {};
        event.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
        event.key.scancode = code;
        event.key.key = SDL_GetKeyFromScancode(code, SDL_KMOD_NONE, false);
        event.key.down = down;
        send(event);
    }
    void tap(SDL_Scancode code) {
        key(code, true);
        key(code, false);
        go(0);
    }
    void button(SDL_JoystickID pad, SDL_GamepadButton button, bool down) {
        SDL_Event event = {};
        event.type = down ? SDL_EVENT_GAMEPAD_BUTTON_DOWN : SDL_EVENT_GAMEPAD_BUTTON_UP;
        event.gbutton.which = pad;
        event.gbutton.button = static_cast<Uint8>(button);
        send(event);
    }
    void axis(SDL_JoystickID pad, SDL_GamepadAxis axis, float value) {
        SDL_Event event = {};
        event.type = SDL_EVENT_GAMEPAD_AXIS_MOTION;
        event.gaxis.which = pad;
        event.gaxis.axis = static_cast<Uint8>(axis);
        event.gaxis.value = static_cast<Sint16>(value * 32767);
        send(event);
    }
    // In layout units of the picture. Button 0 only moves there.
    void mouse(SDL_FPoint place, Uint8 button = 0, std::size_t window = 0) {
        RaceWindow& target = *screen.windows()[window];
        int width = 0;
        int height = 0;
        SDL_GetWindowSize(target.window(), &width, &height);
        const PictureArea area = pictureAreaIn(width, height, m_drawing.renderer->settings().aspect_ratio);
        const float x = static_cast<float>(area.left) + place.x * static_cast<float>(area.height) / 1080;
        const float y = static_cast<float>(area.top) + place.y * static_cast<float>(area.height) / 1080;
        SDL_Event event = {};
        if (button == 0) {
            event.type = SDL_EVENT_MOUSE_MOTION;
            event.motion.windowID = SDL_GetWindowID(target.window());
            event.motion.x = x;
            event.motion.y = y;
        } else {
            event.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
            event.button.windowID = SDL_GetWindowID(target.window());
            event.button.button = button;
            event.button.x = x;
            event.button.y = y;
        }
        send(event);
        go(0);
    }
    void click(const SDL_FRect& rect, float across = 0.3f, Uint8 button = SDL_BUTTON_LEFT, std::size_t window = 0) {
        mouse({rect.x + rect.w * across, rect.y + rect.h / 2}, button, window);
    }
    void clickRow(const char* label_key, float across = 0.3f, std::size_t window = 0) {
        RaceMenu* const menu = screen.menu();
        const int row = menu != nullptr ? findRow(menu->rows(), langText(label_key)) : -1;
        expect(row >= 0, label_key);
        if (row >= 0) {
            click(menu->rowRect(row), across, SDL_BUTTON_LEFT, window);
        }
    }

    const World& world() const { return race.world(); }
    const Rider& rider(std::size_t player = 0) const { return *world().riders.find(race.ownRiders()[player]); }
    float speed(std::size_t player = 0) const { return rider(player).machine.body.speed; }
    Vec3d eye() { return screen.frame(0).views[0].camera.eye; }
    void waitForStart() {
        for (int i = 0; i < 1200 && world().race.phase == RacePhase::COUNTDOWN; i++) {
            go(0);
        }
    }

    // What a window shows, in all sizes. Also looks whether all texts fit.
    void picture(const std::string& name, std::size_t window = 0) {
        for (const Size& size : PICTURE_SIZES) {
            reportAlive();
            const ImageId image = m_drawing.renderer->addImage(size.width, size.height);
            s_drawn.clear();
            watchDrawnText(onDrawnText);
            Frame frame = screen.frame(window, size.width, size.height);
            watchDrawnText(nullptr);
            checkTexts(name, screen.windows()[window]->width());
            frame.window = {};
            frame.image = image;
            expect(m_drawing.renderer->draw({&frame, 1}) == DrawResult::DRAWN, "a picture is drawn");
            savePicture(m_drawing.renderer->readImage(image), std::format("{}/{}_{}x{}.ppm", m_folder, name, size.width, size.height));
            m_drawing.renderer->remove(image);
        }
        screen.frame(window);
    }

    Picture look(int width, int height) {
        const ImageId image = m_drawing.renderer->addImage(width, height);
        Frame frame = screen.frame(0, width, height);
        frame.window = {};
        frame.image = image;
        expect(m_drawing.renderer->draw({&frame, 1}) == DrawResult::DRAWN, "a picture is drawn");
        Picture result = m_drawing.renderer->readImage(image);
        m_drawing.renderer->remove(image);
        return result;
    }

private:
    static void checkTexts(const std::string& name, float width) {
        for (const ShownText& drawn : s_drawn) {
            const SDL_FRect& place = drawn.place;
            const bool fits = place.x >= 0 && place.y >= 0 && place.x + place.w <= width && place.y + place.h <= 1080;
            if (!fits || drawn.text.ends_with("...")) {
                std::printf("      %s: \"%s\" at %.0f,%.0f, %.0f wide\n", name.c_str(), drawn.text.c_str(), place.x, place.y, place.w);
                expect(false, "a text fits");
            }
        }
    }

public:
    Settings settings;
    RaceChoices choices;  // of the next race, too

private:
    Drawing& m_drawing;
    std::string m_folder;
    Uint64 m_now = SDL_NS_PER_SECOND;
    Uint64 m_picture_ns;

public:
    StagedRace race;
    GameUi ui;
    RaceScreen screen;
};

// --- Input alone ---

SDL_Event keyEvent(SDL_Scancode code, bool down, Uint64 time) {
    SDL_Event event = {};
    event.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
    event.key.scancode = code;
    event.common.timestamp = time;
    return event;
}
SDL_Event axisEvent(SDL_JoystickID pad, SDL_GamepadAxis axis, int value, Uint64 time) {
    SDL_Event event = {};
    event.type = SDL_EVENT_GAMEPAD_AXIS_MOTION;
    event.gaxis.which = pad;
    event.gaxis.axis = static_cast<Uint8>(axis);
    event.gaxis.value = static_cast<Sint16>(value);
    event.common.timestamp = time;
    return event;
}

void testInput() {
    const Controls controls = n64Controls();
    RaceInput input(controls);
    RaceChoices choices;
    const std::vector<SDL_JoystickID> pads = {PAD_1, PAD_2};

    input.setDevices(assignDevices(choices, controls, pads));
    input.handleEvent(keyEvent(SDL_SCANCODE_SPACE, true, 100));
    input.handleEvent(keyEvent(SDL_SCANCODE_SPACE, false, 105));
    input.handleEvent(keyEvent(SDL_SCANCODE_Q, true, 250));
    input.advanceTo(200);
    expect(input.inputOf(0).buttons == RideButtons{RideButton::WHEELIE}, "a short press between two steps counts, a later one waits");
    input.advanceTo(300);
    expect(input.inputOf(0).buttons == RideButtons{RideButton::TAUNT}, "and only for one step");
    input.handleEvent(keyEvent(SDL_SCANCODE_Q, false, 301));
    input.handleEvent(keyEvent(SDL_SCANCODE_SPACE, true, 302));
    input.handleEvent(keyEvent(SDL_SCANCODE_SPACE, false, 303));
    input.lookAt(303);
    expect(input.inputOf(0).buttons == RideButtons{RideButton::WHEELIE}, "a step that isn't over shows what is pressed already");
    input.lookAt(305);
    expect(input.inputOf(0).buttons == RideButtons{RideButton::WHEELIE}, "for as long as it lasts");
    input.advanceTo(306);
    expect(input.inputOf(0).buttons == RideButtons{RideButton::WHEELIE}, "and at its end");
    input.lookAt(307);
    expect(input.inputOf(0).buttons == RideButtons{}, "but not in the next one");
    input.handleEvent(keyEvent(SDL_SCANCODE_UP, true, 310));
    input.handleEvent(axisEvent(PAD_2, SDL_GAMEPAD_AXIS_LEFTX, -32768, 320));
    input.advanceTo(400);
    expect(input.inputOf(0).throttle == 0 && input.inputOf(0).steer == -80, "alone, all keys and gamepads work, but only those of the last device");
    input.handleEvent(axisEvent(PAD_2, SDL_GAMEPAD_AXIS_LEFTX, 2000, 410));
    input.handleEvent(axisEvent(PAD_1, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, 20000, 415));
    input.handleEvent(keyEvent(SDL_SCANCODE_UP, false, 420));
    input.advanceTo(500);
    input.advanceTo(600);
    const RiderInput half = input.inputOf(0);
    expect(half.steer == 0 && half.throttle == 255, "a trigger pulled more than half is full throttle, as the N64's button, and the stick's middle is still");

    // All that a ride needs has its key.
    const std::pair<N64Input, RideButton> BUTTONS[] = {{N64_B, RideButton::BRAKE}, {N64_R, RideButton::BRAKE}, {N64_A, RideButton::WHEELIE},
        {N64_L, RideButton::TAUNT}, {N64_C_UP, RideButton::NEXT_WEAPON}, {N64_C_RIGHT, RideButton::PUNCH}, {N64_C_DOWN, RideButton::BACKHAND}, {N64_C_LEFT, RideButton::KICK}, {LIGHTS_INPUT, RideButton::LIGHTS}};
    bool all_work = true;
    input.releaseAll();
    Uint64 time = 1000;
    for (int set = 0; set < 2; set++) {
        for (const auto& [control, wanted] : BUTTONS) {
            input.handleEvent(keyEvent(controls.players[set].keys[control], true, time));
            input.advanceTo(time + 1);
            all_work &= input.inputOf(0).buttons == RideButtons{wanted};
            input.handleEvent(keyEvent(controls.players[set].keys[control], false, time + 2));
            time += 10;
        }
    }
    expect(all_work, "every button of a ride has a key on both sides");

    constexpr std::array LEFT = {true, false, false, false}, RIGHT = {false, true, false, false}, BOTH = {true, true, false, false};
    choices.player_count = 2;
    std::vector<PlayerDevices> devices = assignDevices(choices, controls, {});
    expect(devices[0].keys == LEFT && devices[1].keys == RIGHT, "two without gamepads share the keyboard");
    devices = assignDevices(choices, controls, {pads.data(), 1});
    expect(devices[0].keys == BOTH && devices[1].gamepads == std::vector{PAD_1}, "with one gamepad the second player gets it");
    devices = assignDevices(choices, controls, pads);
    expect(devices[0].gamepads == std::vector{PAD_1} && devices[1].gamepads == std::vector{PAD_2}, "with two, each has one");
    choices.players[1].device = DEVICE_MOUSE;
    devices = assignDevices(choices, controls, {});
    expect(devices[1].mouse && devices[1].keys == RIGHT && devices[0].keys == LEFT, "who takes the mouse keeps his keys, and so does the other");
    choices.player_count = 4;
    devices = assignDevices(choices, controls, {});
    expect(devices[2].hasNone() && devices[3].hasNone(), "a third and a fourth player without anything are told");
    Controls with_third = controls;
    bindKey(with_third, 2, N64_Z, SDL_SCANCODE_7);
    devices = assignDevices(choices, with_third, {});
    expect(!devices[2].hasNone() && devices[2].keys[2] && devices[3].hasNone(), "until they get keys");
    choices.player_count = 3;
    choices.players[1].device = DEVICE_GAMEPAD;
    choices.players[0].device = DEVICE_KEYS;
    devices = assignDevices(choices, controls, {pads.data(), 1});
    expect(devices[2].keys == RIGHT, "or if the second player doesn't need his");
}

SDL_Event buttonEvent(SDL_JoystickID pad, SDL_GamepadButton button, bool down, Uint64 time) {
    SDL_Event event = {};
    event.type = down ? SDL_EVENT_GAMEPAD_BUTTON_DOWN : SDL_EVENT_GAMEPAD_BUTTON_UP;
    event.gbutton.which = pad;
    event.gbutton.button = static_cast<Uint8>(button);
    event.common.timestamp = time;
    return event;
}

// Each player rides with the device that he used last.
void testDeviceInUse() {
    constexpr int DRIFT = 8000, RESTING = 14000, FULL = 32767;  // of 32767
    const Controls controls = n64Controls();
    RaceInput input(controls);
    RaceChoices choices;
    input.setDevices(assignDevices(choices, controls, std::vector{PAD_1, PAD_2}));
    Uint64 time = 100;
    const auto after = [&](const SDL_Event& event, bool is_typing = false) {
        input.handleEvent(event, is_typing);
        input.advanceTo(time);
        time += 100;
        return input.inputOf(0);
    };

    after(keyEvent(SDL_SCANCODE_W, true, time));
    after(axisEvent(PAD_1, SDL_GAMEPAD_AXIS_LEFTX, DRIFT, time));
    RiderInput now = after(axisEvent(PAD_1, SDL_GAMEPAD_AXIS_LEFT_TRIGGER, RESTING, time));
    expect(now.steer == 0 && now.throttle == 255 && now.buttons == RideButtons{} && input.deviceInUse(0) == KEYS_AND_MOUSE,
           "a drifting stick and a resting trigger neither ride nor take over");
    now = after(axisEvent(PAD_1, SDL_GAMEPAD_AXIS_LEFTX, -FULL, time));
    expect(now.steer == -80 && now.throttle == 0 && input.deviceInUse(0) == PAD_1, "a push of the stick takes over and steers already");
    now = after(axisEvent(PAD_1, SDL_GAMEPAD_AXIS_LEFTX, -RESTING, time));
    expect(now.steer < 0 && now.steer > -80, "then it steers by degrees");
    after(axisEvent(PAD_1, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, FULL, time));
    now = after(keyEvent(SDL_SCANCODE_D, true, time));
    expect(now.steer == 80 && now.throttle == 255 && input.deviceInUse(0) == KEYS_AND_MOUSE, "a key takes over and steers already");
    now = after(axisEvent(PAD_1, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, FULL - 3000, time));
    expect(now.steer == 80 && input.deviceInUse(0) == KEYS_AND_MOUSE, "a trigger that is still held doesn't take over again");
    after(axisEvent(PAD_1, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, 0, time));
    now = after(axisEvent(PAD_1, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, FULL, time));
    expect(now.throttle == 255 && now.steer < 0 && input.deviceInUse(0) == PAD_1, "but one that is pulled again does");
    input.handleEvent(buttonEvent(PAD_2, SDL_GAMEPAD_BUTTON_SOUTH, true, time));
    now = after(buttonEvent(PAD_2, SDL_GAMEPAD_BUTTON_SOUTH, false, time));
    expect(now.buttons == RideButtons{RideButton::WHEELIE} && now.throttle == 0 && input.deviceInUse(0) == PAD_2, "so does a short press on another gamepad");
    after(keyEvent(SDL_SCANCODE_F11, true, time));
    after(keyEvent(SDL_SCANCODE_A, true, time), true);
    expect(input.deviceInUse(0) == PAD_2, "keys that aren't for riding, or that write something, don't");
    input.setDevices(assignDevices(choices, controls, std::vector{PAD_1}));
    expect(input.deviceInUse(0) == KEYS_AND_MOUSE, "without that gamepad the keys are left");

    choices.player_count = 2;
    choices.players[0].device = DEVICE_KEYS;
    choices.players[1].device = DEVICE_GAMEPAD;
    input.releaseAll();
    input.setDevices(assignDevices(choices, controls, std::vector{PAD_1, PAD_2}));
    expect(input.deviceInUse(0) == KEYS_AND_MOUSE && input.deviceInUse(1) == PAD_1, "who has only a gamepad rides with it from the start");
    after(axisEvent(PAD_1, SDL_GAMEPAD_AXIS_LEFTX, FULL, time));
    after(keyEvent(SDL_SCANCODE_LEFT, true, time));
    after(buttonEvent(PAD_2, SDL_GAMEPAD_BUTTON_SOUTH, true, time));
    now = after(keyEvent(SDL_SCANCODE_A, true, time));
    expect(now.steer == -80 && now.buttons == RideButtons{} && input.inputOf(1).steer == 80 && input.deviceInUse(0) == KEYS_AND_MOUSE && input.deviceInUse(1) == PAD_1,
           "two players with different devices don't disturb each other");
}

// --- Races ---

// Remembers where the first rider was after a certain step.
class WatchedRace : public LocalRace {
public:
    using LocalRace::LocalRace;
    static constexpr std::uint32_t WATCHED_STEP = 290;  // 11.6 seconds
    void step(std::span<const RiderInput> inputs, std::vector<RideEvent>& events) override {
        LocalRace::step(inputs, events);
        look();
    }
    void redo(std::span<const RiderInput> inputs, std::vector<RideEvent>& events) override {
        LocalRace::redo(inputs, events);
        look();
    }
    Vec3f place;

private:
    void look() {
        if (world().step == WATCHED_STEP) {
            place = world().riders.find(ownRiders()[0])->machine.body.pos;
        }
    }
};

// Keeps what happened in each step, as it was in the end: a step that is done again counts once.
class ToldRace : public LocalRace {
public:
    using LocalRace::LocalRace;
    void step(std::span<const RiderInput> inputs, std::vector<RideEvent>& events) override {
        LocalRace::step(inputs, events);
        steps.push_back(events.size());
    }
    void redo(std::span<const RiderInput> inputs, std::vector<RideEvent>& events) override {
        LocalRace::redo(inputs, events);
        steps.back() = events.size();
        redone++;
    }
    std::vector<std::size_t> steps;
    int redone = 0;
};

// A folder whose mods/ has the base mod, and one that is only for a test.
fs::path modsWith(const std::string& folder, const std::string& id, const std::string& ui) {
    const fs::path place = fs::path(folder) / id;
    fs::create_directories(place / "mods" / id);
    fs::copy(fs::path(PORT_FOLDER) / "mods/base", place / "mods/base", fs::copy_options::recursive | fs::copy_options::overwrite_existing);
    std::ofstream(place / "mods" / id / "mod.json") << std::format(R"({{ "id": "{0}", "version": 1, "name": "{0}", "kind": "visual" }})", id);
    std::ofstream(place / "mods" / id / "ui.lua") << ui;
    return place;
}

// The menus of a race with a mod's row, its own menu, and with scripts that fail.
void testScriptMenus(Drawing& drawing, const std::string& folder) {
    const auto findCaption = [](RaceMenu& menu, const std::string& label) { return findRow(menu.rows(), label); };
    {
        const fs::path mods = modsWith(folder, "rows", R"(
            local failed = 0
            hud.add("rows:cheat", function() if not pcall(game.leave) and not pcall(camera.zoom, 1) then draw.text("no", 5, 5) end end)
            menu.addRow("base:pause", function()
                return { kind = Row.ACTION, label = "Mine", on_use = function() menu.open("rows:menu") end }
            end, { after = "options" })
            menu.add("rows:menu", { title = "Mine", rows = function()
                local rows = { { kind = Row.ACTION, label = "Closer", on_use = function() camera.zoom(-1) end },
                               { kind = Row.ACTION, label = "Again", on_use = game.restart }, { kind = Row.ACTION, label = "On", on_use = game.resume },
                               { kind = Row.ACTION, label = "Fails", on_use = function() error("oh") end },
                               { kind = Row.SLIDER, label = "Slide", value = failed, min = 0, max = 10, on_change = function(n) failed = n end } }
                for i = 1, 30 do rows[#rows + 1] = { kind = Row.ACTION, label = "Row " .. i } end
                return rows
            end })
        )");
        Hands ride(drawing, choose("base:track_milk_run"), folder, 60, mods);
        ride.waitForStart();
        ride.go(0.5);
        expect(!ride.screen.isDone(), "a piece of the HUD can't leave the race");
        ride.tap(SDL_SCANCODE_ESCAPE);
        RaceMenu* menu = ride.screen.menu();
        const int own = findCaption(*menu, "Mine");
        expect(own > 0 && menu->rows()[static_cast<std::size_t>(own) - 1].label == langText("main.options"), "a mod's row is where it wants");
        ride.picture("menu_pause");
        ride.click(menu->rowRect(own));
        ride.picture("menu_mod");
        const Vec3d eye = ride.eye();
        const std::uint32_t step = ride.world().step;
        ride.click(menu->rowRect(findCaption(*menu, "Closer")));
        ride.go(1);
        const Vec3d closer = ride.eye();
        expect(std::hypot(eye.x - closer.x, eye.y - closer.y, eye.z - closer.z) > 0.2 && ride.world().step == step, "its menu moves the camera, not the race");
        ride.click(menu->rowRect(findCaption(*menu, "Fails")));
        expect(ride.screen.menu() == menu, "one of its rows fails, and the menu is still there");
        ride.picture("menu_mod_failed");
        ride.tap(SDL_SCANCODE_ESCAPE);
        expect(findCaption(*menu, langText("race.pause.go_on")) == 0, "Escape goes back to the menu below");
        ride.click(menu->rowRect(findCaption(*menu, "Mine")));
        ride.click(menu->rowRect(findCaption(*menu, "On")));
        ride.go(0.5);
        expect(ride.screen.menu() == nullptr && ride.world().step > step, "game.resume() closes all of them");
        ride.tap(SDL_SCANCODE_ESCAPE);
        expect(findCaption(*ride.screen.menu(), langText("race.pause.go_on")) == 0, "and the next time it begins with the first");
        ride.click(ride.screen.menu()->rowRect(own));
        ride.click(ride.screen.menu()->rowRect(findCaption(*ride.screen.menu(), "Again")));
        expect(ride.screen.menu() == nullptr && ride.world().race.phase == RacePhase::COUNTDOWN, "game.restart() begins anew");
    }
    {
        // Only in the Big Game it costs anything to leave.
        RaceChoices choices = choose("base:track_milk_run");
        choices.big_game = BigGameRide{};
        Hands ride(drawing, choices, folder);
        ride.waitForStart();
        ride.tap(SDL_SCANCODE_ESCAPE);
        ride.clickRow("main.options");
        ride.picture("menu_pause_options");
        const int volume = ride.settings.music_volume_race;
        ride.tap(SDL_SCANCODE_LEFT);
        expect(ride.settings.music_volume_race != volume, "the pause menu changes how loud the music is");
        ride.clickRow("race.pause.camera");
        ride.picture("menu_camera");
        ride.tap(SDL_SCANCODE_ESCAPE);
        ride.tap(SDL_SCANCODE_ESCAPE);
        ride.clickRow("race.pause.quit");
        ride.picture("menu_pause_quit");
        ride.tap(SDL_SCANCODE_RETURN);
        expect(!ride.screen.isDone() && findCaption(*ride.screen.menu(), langText("race.pause.quit")) >= 0, "it asks, and begins with No");
        ride.clickRow("race.pause.quit");
        ride.clickRow("big_game.yes");
        expect(ride.screen.isDone(), "Yes leaves");
    }
    {
        Hands ride(drawing, choose("base:track_milk_run"), folder);
        ride.waitForStart();
        ride.tap(SDL_SCANCODE_ESCAPE);
        ride.picture("menu_pause_desktop");
        ride.clickRow("race.pause.desktop");
        ride.picture("menu_pause_desktop_asks");
        ride.tap(SDL_SCANCODE_RETURN);
        expect(!ride.screen.wantsQuit() && findCaption(*ride.screen.menu(), langText("race.pause.desktop")) >= 0, "quitting the game asks too, and begins with No");
        ride.clickRow("race.pause.desktop");
        ride.clickRow("big_game.yes");
        expect(ride.screen.wantsQuit(), "Yes ends the program");
    }
    {
        // The example that the guide tells people to copy.
        const fs::path mods = modsWith(folder, "example_gap", "");
        fs::copy(fs::path(PORT_FOLDER) / "mods/example_gap", mods / "mods/example_gap", fs::copy_options::recursive | fs::copy_options::overwrite_existing);
        Hands ride(drawing, choose("base:track_milk_run", 2), folder, 60, mods);
        ride.waitForStart();
        const auto gapsShown = [&](const char* name) {
            ride.picture(name);
            return std::ranges::count_if(s_drawn, [](const auto& drawn) { return drawn.text.ends_with(" m") && drawn.text.find("  ") != std::string::npos; });
        };
        expect(gapsShown("example_gap") == 2, "the example shows both players how far the other is");
        ride.tap(SDL_SCANCODE_ESCAPE);
        RaceMenu* const menu = ride.screen.menu();
        const int own = findCaption(*menu, "Nearest rider");
        expect(own > 0, "its row is in the menu, in words of its own language file");
        ride.click(menu->rowRect(own));
        expect(menu->rows().size() == 4 && menu->rows()[1].kind == RowKind::SLIDER, "and opens its menu");
        ride.picture("example_gap_menu");
        ride.click(menu->rowRect(0));
        ride.tap(SDL_SCANCODE_ESCAPE);
        ride.tap(SDL_SCANCODE_ESCAPE);
        expect(ride.screen.menu() == nullptr && gapsShown("example_gap_off") == 0, "where it is turned off");
    }
    // One mod's menu fails while it is shown; the other time the base game's own file is broken.
    const fs::path failing = modsWith(folder, "failing", "menu.replace('base:pause', { title = 'x', rows = function() return nothing.here end })");
    const fs::path broken = modsWith(folder, "broken", "");
    std::ofstream(broken / "mods/base/menus/pause.lua") << "this is no Lua";
    for (const fs::path& mods : {failing, broken}) {
        Hands ride(drawing, choose("base:track_milk_run"), folder, 60, mods);
        ride.go(1);
        ride.tap(SDL_SCANCODE_ESCAPE);
        expect(ride.screen.menu() != nullptr && ride.screen.menu()->rows().size() == 2, "a broken menu still has two rows");
        ride.picture("menu_" + mods.filename().string());
        const std::uint32_t step = ride.world().step;
        ride.clickRow("race.pause.go_on");
        ride.go(0.5);
        expect(ride.screen.menu() == nullptr && ride.world().step > step, "one goes on");
        ride.tap(SDL_SCANCODE_ESCAPE);
        ride.clickRow("race.pause.leave");
        expect(ride.screen.isDone(), "the other leaves");
    }
}

// A race that is over whenever the test wants.
class EndedRace : public LocalRace {
public:
    using LocalRace::LocalRace;
    const World& world() const override {
        if (!is_over) {
            return LocalRace::world();
        }
        m_shown = LocalRace::world();
        m_shown.race.phase = RacePhase::OVER;
        // One has finished and one is out. All the others still ride.
        if (has_some_done) {
            int number = 0;
            for (auto [id, rider] : m_shown.riders) {
                rider.info.finished = number == 0;
                rider.info.wrecked = number == 1;
                number++;
            }
        }
        return m_shown;
    }
    bool is_over = false;
    bool has_some_done = false;

private:
    mutable World m_shown;
};

void testResultWindows(Drawing& drawing, const std::string& folder) {
    RaceChoices choices = choose("base:track_milk_run", 2);
    choices.has_own_windows = true;
    Settings settings = Hands::startSettings();
    EndedRace race(drawing.assets, choices, settings.bugs);
    GameUi ui(settings);
    RaceScreen screen(drawing, race, withLauncher(ui, settings), settings, folder + "/settings.txt", choices, nullptr, silentSound());
    const auto at = [](double seconds) { return SDL_NS_PER_SECOND + static_cast<Uint64>(seconds * 1e9); };
    screen.moveOn(at(0));
    screen.moveOn(at(0.1));
    race.is_over = true;
    for (int i = 0; i < 30; i++) {
        screen.moveOn(at(0.2 + i * 0.1));
        screen.frame(0);
        screen.frame(1);
    }
    expect(!screen.isDone() && screen.menu() != nullptr && findRow(screen.menu()->rows(), langText("big_game.go_on")) >= 0, "the end of the race shows until somebody goes on");
    screen.handleEvent(buttonEvent(PAD_2, SDL_GAMEPAD_BUTTON_SOUTH, true, at(3.2)));
    expect(screen.isDone() && screen.hasEnded() && !screen.wantsCrashes(), "then both windows go back to the launcher");
}

// While the crashes are watched the race's screen is gone. The next one shows the end again, which nobody is told of a second time.
void testEndTwice(Drawing& drawing, const std::string& folder) {
    RaceChoices choices = choose("base:track_milk_run");
    Settings settings = Hands::startSettings();
    EndedRace race(drawing.assets, choices, settings.bugs);
    GameUi ui(settings);
    withLauncher(ui, settings);
    int kept = 0;
    RaceFinale finale;
    finale.keep = [&kept](const Replay& replay) { kept += replay.steps.empty() ? 0 : 1; };
    double seconds = 1;
    for (const char* const button : {"race.end.highlights", "race.end.highlights", "big_game.go_on"}) {
        RaceScreen screen(drawing, race, ui, settings, folder + "/settings.txt", choices, nullptr, silentSound(), &finale);
        const auto go = [&](double how_long) {
            for (const double end = seconds + how_long; seconds < end; seconds += 0.02) {
                screen.moveOn(static_cast<Uint64>(seconds * 1e9));
                screen.frame(0);
            }
        };
        go(race.is_over ? 0 : 8);
        race.is_over = true;
        go(2);
        const int row = screen.menu() != nullptr ? findRow(screen.menu()->rows(), langText(button)) : -1;
        expect(row >= 0, "the end of the race shows");
        if (row >= 0) {
            screen.menu()->rows()[static_cast<std::size_t>(row)].change(1);
            screen.handleEvent(keyEvent(SDL_SCANCODE_F15, true, static_cast<Uint64>(seconds * 1e9)));
        }
        expect(screen.isDone() && screen.hasEnded() && screen.wantsCrashes() == (std::strcmp(button, "race.end.highlights") == 0), button);
    }
    expect(kept == 1, "the replay is kept once");
}

// What the end of a race shows in each part of the window, and its buttons.
void testEndScreen(Drawing& drawing, const std::string& folder) {
    const fs::path mods = modsWith(folder, "nothing", "");  // without the examples
    for (const int players : {1, 2, 4}) {
        RaceChoices choices = choose("base:track_milk_run", players);
        choices.computer_riders.count = 11;
        EndedRace race(drawing.assets, choices, Settings().bugs);
        Hands ride(drawing, choices, folder, 60, mods, {}, &race);
        ride.go(12);
        race.is_over = true;
        ride.go(3);
        ride.picture(std::format("race_end_{}", players));
        const Vec3d eye = ride.eye();
        const std::uint32_t step = race.world().step;
        ride.go(1);
        const Vec3d later = ride.eye();
        expect(race.world().step > step && std::hypot(eye.x - later.x, eye.y - later.y) > 0.2, "the race goes on, and the camera around the riders");
        ride.tap(SDL_SCANCODE_LEFT);
        expect(!ride.screen.isDone(), "one can choose");
        ride.clickRow(players == 1 ? "race.end.highlights" : "big_game.go_on");
        expect(ride.screen.isDone() && ride.screen.hasEnded() && ride.screen.wantsCrashes() == (players == 1), "a click watches the crashes, or goes on");
    }
}

// Only those who are done are in the list, as in the original. To look at.
void testEndList(Drawing& drawing, const std::string& folder) {
    const fs::path mods = modsWith(folder, "nothing", "");
    RaceChoices choices = choose("base:track_milk_run");
    choices.computer_riders.count = 9;
    EndedRace race(drawing.assets, choices, Settings().bugs);
    race.has_some_done = true;
    Hands ride(drawing, choices, folder, 60, mods, {}, &race);
    ride.go(8);
    race.is_over = true;
    ride.go(3);
    ride.picture("race_end_list");
}

// The mouse turns the camera and fights, but only if the player wants that, and never while something else needs the pointer.
void testMouseLook(Drawing& drawing, const std::string& folder) {
    for (const bool has_mouse_look : {false, true}) {
        Controls controls = n64Controls();
        controls.players[0].has_mouse_look = has_mouse_look;
        Hands ride(drawing, choose("base:track_bridge_toll"), folder, 60, {}, controls);
        ride.waitForStart();
        ride.go(1);
        SDL_Window* const window = ride.screen.windows()[0]->window();
        const auto isCaught = [&] { return SDL_GetWindowRelativeMouseMode(window); };
        const auto move = [&](float x, float y) {
            SDL_Event event = {};
            event.type = SDL_EVENT_MOUSE_MOTION;
            event.motion.windowID = SDL_GetWindowID(window);
            event.motion.xrel = x;
            event.motion.yrel = y;
            ride.send(event);
            ride.go(0);
        };
        const auto letGo = [&](Uint8 button) {
            SDL_Event event = {};
            event.type = SDL_EVENT_MOUSE_BUTTON_UP;
            event.button.windowID = SDL_GetWindowID(window);
            event.button.button = button;
            ride.send(event);
            ride.go(0.1);
        };
        const auto hits = [&](Uint8 button, RideButton expected) {
            ride.mouse({200, 700}, button);
            ride.go(0.1);
            const bool is_hit = ride.rider().buttons_before.has(expected);
            letGo(button);
            return is_hit && !ride.rider().buttons_before.has(expected);
        };
        const auto turnWheel = [&](float notches) {
            const Weapon before = ride.rider().body.attack.selected;
            SDL_Event event = {};
            event.type = SDL_EVENT_MOUSE_WHEEL;
            event.wheel.windowID = SDL_GetWindowID(window);
            event.wheel.y = notches;
            ride.send(event);
            ride.go(0.3);
            return ride.rider().body.attack.selected != before;
        };
        expect(isCaught() == has_mouse_look, "the ride has the mouse only with the switch");
        if (!has_mouse_look) {
            const Vec3d eye = ride.eye();
            move(500, 0);
            const Vec3d later = ride.eye();
            expect(std::hypot(eye.x - later.x, eye.y - later.y) < 1.5, "without it the mouse turns nothing");
            expect(!hits(SDL_BUTTON_LEFT, RideButton::PUNCH) && !turnWheel(1), "nor does it fight");
            ride.mouse({200, 700}, SDL_BUTTON_RIGHT);
            expect(ride.screen.menu() != nullptr, "and a right click pauses");
            continue;
        }
        ride.picture("mouse_before");
        const Vec3d eye = ride.eye();
        move(700, 0);
        const Vec3d later = ride.eye();
        ride.picture("mouse_turned");
        expect(std::hypot(eye.x - later.x, eye.y - later.y) > 3, "moving it turns the camera at once");
        move(0, 300);
        expect(ride.eye().z > later.z + 0.5, "and raises it, to look down");
        ride.mouse({200, 700}, SDL_BUTTON_MIDDLE);
        letGo(SDL_BUTTON_MIDDLE);
        ride.go(1);
        ride.picture("mouse_back");
        expect(hits(SDL_BUTTON_LEFT, RideButton::PUNCH), "a left click hits");
        expect(hits(SDL_BUTTON_RIGHT, RideButton::BACKHAND) && ride.screen.menu() == nullptr, "a right click hits backhand, and doesn't pause");

        auto& weapon_count = const_cast<Rider&>(ride.rider()).machine.weapon_count;
        weapon_count[Weapon::CHAIN] = weapon_count[Weapon::TAZER] = 1;
        ride.go(1.5);  // the blow is over
        expect(turnWheel(1) && turnWheel(-1), "the wheel changes the weapon, either way");
        const auto selected = [&] { return ride.rider().body.attack.selected; };
        const Weapon first = selected();
        turnWheel(1);
        turnWheel(1);
        const Weapon third = selected();
        for (int i = 0; i < 20 && selected() != first; i++) {
            turnWheel(1);
        }
        turnWheel(2);
        expect(third != first && selected() == third, "two notches at once count as two");

        ride.tap(SDL_SCANCODE_ESCAPE);
        ride.go(0.1);
        expect(ride.screen.menu() != nullptr && !isCaught(), "the pause menu gets the pointer");
        RaceMenu* const menu = ride.screen.menu();
        const int row = menu != nullptr ? findRow(menu->rows(), langText("race.pause.go_on")) : -1;
        expect(row >= 0, "there is a row to go on");
        ride.click(menu->rowRect(std::max(row, 0)));
        bool is_hit = false;
        for (int i = 0; i < 12; i++) {
            ride.go(0);
            is_hit = is_hit || ride.rider().buttons_before.has(RideButton::PUNCH);
        }
        expect(ride.screen.menu() == nullptr && !is_hit && isCaught(), "the click that goes on hits nobody, and the ride has the mouse again");
        letGo(SDL_BUTTON_LEFT);
        ride.tap(SDL_SCANCODE_F3);
        ride.go(0.1);
        expect(!isCaught() && !hits(SDL_BUTTON_LEFT, RideButton::PUNCH), "and so does the debug panel");
        ride.tap(SDL_SCANCODE_F3);
        ride.go(0.1);
        expect(isCaught(), "until it closes");
        ride.settings.has_debug_panel = false;
        ride.tap(SDL_SCANCODE_F3);
        ride.go(0.1);
        expect(isCaught(), "F3 does nothing while the panel is off in the settings");
        ride.settings.has_debug_panel = true;
        ride.tap(SDL_SCANCODE_F1);
        ride.settings.controls.players[0].has_mouse_look = false;
        ride.tap(SDL_SCANCODE_F1);
        ride.go(0.1);
        expect(ride.screen.menu() == nullptr && !isCaught(), "it can be switched off during the race");
    }
    Controls controls, read;
    controls.players[1].has_mouse_look = true;
    readControl(read, "mouse_look2", "1");
    expect(read == controls && writeControls(controls).find("mouse_look2=1\n") != std::string::npos, "the switch is saved");
}

// All that a script can draw, in one part of the window and in several. To look at.
void testScriptPictures(Drawing& drawing, const std::string& folder) {
    const fs::path mods = modsWith(folder, "painter", R"(
        hud.add("painter:all", function(view)
            local x, y = view.width / 2 - 60, 60
            for i, font in ipairs({ Font.ORIGINAL_SMALL, Font.ORIGINAL_MEDIUM, Font.ORIGINAL_LARGE, Font.SHARP }) do
                local text = i == 2 and "0123" or "Road 64_"
                local look = { font = font, size = i == 4 and 11 or draw.fontSize(font), shadow = true, color = color(1, 0.6, 0.2) }
                draw.box(x, y, draw.textWidth(text, look), look.size, color(0, 0, 1, 0.5))
                draw.text(text, x, y, look)
                y = y + look.size + 4
            end
            draw.text("right", view.width, 40, { align = Align.RIGHT, size = 10 })
            draw.text("middle", view.width / 2, 40, { align = Align.CENTER, size = 22, font = Font.ORIGINAL_SMALL, shadow = true })
            draw.picture("base:sprite_turn_left", 10, 60)
            draw.picture("base:sprite_turn_left", 60, 60, { mirror = true, turn = 45, color = color(1, 1, 1, 0.5) })
            draw.picture("base:sprite_turn_left", 10, 110, { right = 0.5, width = 48, height = 48 })
            draw.clip(70, 120, 30, 30, function() draw.box(0, 0, 500, 500, Color.RED) end)
            draw.triangles({ { 10, 170 }, { 50, 170, color = Color.RED }, { 10, 200, color = Color.CREAM } }, { color = Color.BLACK })
            draw.triangles({ { 60, 170, u = 0, v = 0 }, { 100, 170, u = 1, v = 0 }, { 60, 200, u = 0, v = 1 } }, { picture = "base:sprite_turn_left" })
            draw.box(-500, 215, 5000, 2, Color.WHITE)
            draw.text(view.column .. " " .. view.row, view.width / 2, 222, { size = 8 })
        end)
        hud.add("painter:whole", function(view) draw.box(view.width / 2 - 20, 1, 40, 4, Color.RED) end, { whole_window = true })
    )");
    for (const int players : {1, 2, 4}) {
        Hands ride(drawing, choose("base:track_milk_run", players), folder, 60, mods);
        ride.go(6);
        ride.picture(std::format("script_{}", players));
    }
}

// What scripts draw into the world, an object that moves, and things that are taken away. To look at.
void testWorldDrawing(Drawing& drawing, const std::string& folder) {
    const fs::path mods = modsWith(folder, "drawer", R"(
        local x0, y0, z0, dx, dy
        world.addDrawing("drawer:spiral", function(view)
            local x, y, z, to_x, to_y = draw.camera()
            if view.seconds < 2.5 then return end
            if not x0 then
                local length = math.sqrt((to_x - x) ^ 2 + (to_y - y) ^ 2)
                x0, y0, z0, dx, dy = x, y, z, (to_x - x) / length, (to_y - y) / length
            end
            local function at(ahead, left, up) return x0 + dx * ahead - dy * left, y0 + dy * ahead + dx * left, z0 + up end
            for i = 1, 600 do
                local angle, radius = i * 0.2 + view.seconds, 0.5 + i / 150
                local px, py, pz = at(25 + radius * math.cos(angle), radius * math.sin(angle), i / 100 - 3)
                draw.sprite("base:sprite_smoke_puff_1", px, py, pz, { width = 0.5, color = color(1, i / 600, 0.2, 0.8) })
            end
            for ahead = 20, 400, 20 do
                for side = -1, 1, 2 do
                    local ax, ay, az = at(ahead, side * (6 + ahead / 5), -5)
                    draw.line(ax, ay, az, ax, ay, az + 12, { width = 0.4, color = side == 1 and Color.RED or color(0, 0.4, 1) })
                end
            end
            if view.seconds > 4 then
                local cx, cy, cz = at(-15, 0, 25)
                local tx, ty, tz = at(25, 0, 0)
                draw.setCamera(cx, cy, cz, tx, ty, tz)
            end
            local mx, my, mz = at(14, 4, -2.3)
            draw.model("base:model_car_taxi", mx, my, mz, { heading = 45 })
            local sx, sy, sz = at(14, 1.5, 0)
            local width, height = draw.pictureSize("drawer:sprite_dot")
            assert(width == 8 and height == 16)
            draw.sprite("drawer:sprite_dot", sx, sy, sz, { width = 0.5, turn = 30 })
            sx, sy, sz = at(14, 0, 1)
            draw.model("drawer:model_box", sx, sy, sz, { heading = 90, scale = 2, color = color(1, 1, 1, 0.7) })
            local ax, ay, az = at(16, -3, -2)
            local bx, by, bz = at(16, -6, -2)
            draw.triangles({ { ax, ay, az, color = Color.RED }, { bx, by, bz, color = color(0, 1, 0) }, { ax, ay, az + 3, color = color(0, 0, 1, 0.2) } })
            particles.add({ x = mx, y = my, z = mz + 3, velocity = { z = 4 }, life = 1, size = 0.2, end_size = 1, gravity = 2 })
        end)
    )");
    // Its own picture and model, which nothing but the drawing asks for.
    const fs::path own = mods / "mods/drawer";
    fs::create_directories(own / "sprites");
    fs::create_directories(own / "models");
    SDL_Surface* const dot = SDL_CreateSurface(8, 16, SDL_PIXELFORMAT_RGBA32);
    SDL_FillSurfaceRect(dot, nullptr, SDL_MapSurfaceRGBA(dot, 255, 0, 255, 255));
    expect(SDL_SavePNG(dot, (own / "sprites/sprite_dot.png").string().c_str()), "a picture for the mod");
    SDL_DestroySurface(dot);
    std::ofstream(own / "models/model_box.glb", std::ios::binary) << movingGlb({{"body", -1, {}, 1}}, "");
    for (const auto& [track, players] : {std::pair("milk_run", 1), {"milk_run", 2}, {"rush_hour", 1}}) {
        Hands ride(drawing, choose((std::string("base:track_") + track).c_str(), players), folder, 60, mods);
        ride.go(3);
        ride.picture(std::format("world_drawing_{}_{}", track, players));
        ride.go(1.5);  // now the script has the camera
        ride.picture(std::format("own_camera_{}_{}", track, players));
    }
    Hands ride(drawing, choose("base:track_milk_run", 1), folder, 60, mods);
    const std::size_t standing = ride.race.world().content.things->standing.size();
    ride.go(1);
    ride.picture("things_there");
    ride.race.stage = [standing](World& world) {
        if (world.taken_things.empty()) {
            for (std::uint32_t i = 0; i < standing; i++) {
                world.taken_things.push_back(i);
            }
        }
    };
    ride.go(0.2);
    ride.picture("things_taken");
    ride.race.stage = [](World& world) { world.taken_things.clear(); };
    ride.go(0.2);
    ride.picture("things_back");

    // An object goes past, as high as a rider.
    ObjectId id;
    ride.race.stage = [&](World& world) {
        if (!id) {
            const Rider& rider = *world.riders.find(ride.race.ownRiders()[0]);
            const auto& kinds = drawing.assets.world.object_kinds;
            const auto kind = std::ranges::find(kinds, std::string("base:model_car_taxi"), [](const auto& object) { return object.model.text(); });
            const Vec3f ahead = RR_quatRotate(rider.body.body.quat, {8, 3, 0});
            id = addObject(world, kind != kinds.end() ? static_cast<int>(kind - kinds.begin()) : 0, RR_vec3Add(rider.body.body.pos, ahead), 0);
            MovingObject& object = *world.objects.find(id);
            object.scale = 0.5f;
            object.is_solid = false;
            object.vel = {0, 0, 1};
        }
    };
    ride.go(1);
    ride.picture("object");
    expect(ride.race.world().objects.find(id) != nullptr, "the object is in the race");
}

// How long the CPU works for a race with so many sprites of a script.
void testDrawingCost(Drawing& drawing, const std::string& folder) {
    for (const int count : {0, 1000, 5000}) {
        const fs::path mods = modsWith(folder, std::format("many_{}", count), std::format(R"(
            world.addDrawing("many_{0}:all", function()
                for i = 1, {0} do draw.sprite("base:sprite_smoke_puff_1", i % 100, i // 100, 20) end
            end)
        )", count));
        Hands ride(drawing, choose("base:track_milk_run"), folder, 60, mods);
        ride.go(1);
        constexpr int PICTURES = 300;
        const Uint64 before = SDL_GetTicksNS();
        for (int i = 0; i < PICTURES; i++) {
            ride.screen.moveOn(ride.now());
        }
        std::printf("      moving on with %d sprites takes %.3f ms\n", count, static_cast<double>(SDL_GetTicksNS() - before) / 1e6 / PICTURES);
    }
}

// How long the CPU works for a picture's HUD, letters and all.
void testHudCost(Drawing& drawing, const std::string& folder) {
    for (const auto& [players, style] : {std::pair(1, HudStyle::N64), {2, HudStyle::N64}, {4, HudStyle::N64}, {1, HudStyle::PLAIN}, {4, HudStyle::PLAIN}}) {
        Hands ride(drawing, choose("base:track_milk_run", players), folder);
        ride.settings.hud = static_cast<int>(style);
        ride.go(6);
        constexpr int PICTURES = 1000;
        const Uint64 before = SDL_GetTicksNS();
        for (int i = 0; i < PICTURES; i++) {
            ride.screen.frame(0);
        }
        std::printf("      a picture's HUD takes %.3f ms with %d players, %s\n", static_cast<double>(SDL_GetTicksNS() - before) / 1e6 / PICTURES, players, scriptText(style).c_str());
    }
}

// Keeps every second player beside the one before, a new weapon in everybody's hand and all of them alive, for a long fight.
void holdTogether(World& world) {
    constexpr int WEAPON_STEPS = 50;
    constexpr float APART = 1.1f, HARDEST = 10, PART = 0.1f;
    Rider* first = nullptr;
    for (auto [id, rider] : world.riders) {
        const int step = static_cast<int>(world.step);
        if (step % WEAPON_STEPS == 0) {
            const auto weapon = static_cast<Weapon>(1 + (step / WEAPON_STEPS + static_cast<int>(id.index)) % (WEAPON_COUNT - 1));
            if (isCarried(weapon)) {
                rider.machine.weapon_count[weapon] = 2;
            }
            rider.body.attack.selected = weapon;
            rider.machine.health = rider.machine.max_health;
            rider.body.health = rider.body.max_health;
        }
        if (rider.control != RiderControl::PLAYER || !rider.body.on_bike) {
            continue;
        }
        if (first == nullptr) {
            first = &rider;
            continue;
        }
        const Body& body = first->machine.body;
        if (body.speed > 5) {
            const Vec3f way = RR_vec3Sub(body.pos, rider.machine.body.pos);
            const float ahead = std::clamp(RR_vec3Dot(way, body.axes.x), -HARDEST, HARDEST);
            const float beside = std::clamp(RR_vec3Dot(way, body.axes.y), -HARDEST, HARDEST);
            const Vec3f push = RR_vec3Add(RR_vec3Scale(body.axes.x, ahead * PART), RR_vec3Scale(body.axes.y, (beside - (beside > 0 ? APART : -APART)) * PART));
            rider.machine.body.vel = RR_vec3Add(rider.machine.body.vel, push);
        }
        first = nullptr;
    }
}

// --- The base game's HUD ---

// What the original's HUD had to show in a picture of it, for each player.
struct HudState {
    float rpm, max_rpm, mph, bike, rider;  // the last two from 0 to 1
    std::uint32_t place;
    int lap;
    float gap;
    const char* nearest;
    float to_finish = 0;
};
struct HudScene {
    const char* name;
    const char* track;
    GameMode mode;
    std::vector<HudState> players;
};

void setState(World& world, RiderId id, const HudState& state) {
    Rider& rider = *world.riders.find(id);
    Bike& bike = rider.machine;
    bike.avg_rpm = state.rpm / state.max_rpm * bike.params.max_rpm;
    bike.speedometer = (state.mph + 0.01f) / 2.237f;
    bike.health = state.bike * bike.max_health;
    rider.body.health = state.rider * rider.body.max_health;
    rider.place = state.place;
    rider.info.lap = state.lap - 1;
    for (const auto [other_id, other] : world.riders) {
        if (other_id != id && state.nearest == other.name) {
            rider.info.nearest = other_id;
        }
    }
    rider.info.nearest_gap = state.gap;
    if (state.to_finish > 0) {
        const auto found = std::ranges::find(world.race.order, id, &TrackPos::rider);
        if (found != world.race.order.end()) {
            found->dist = finishDist(*world.content.tracks.find(world.track)->path, world.rules.mode) - state.to_finish;
        }
    }
}

// The same values as in pictures of the original, 4:3, to look at side by side.
void testHudStates(Drawing& drawing, const std::string& folder) {
    const HudScene SCENES[] = {
        {"lap1", "base:track_double_eight", GameMode::THREE_LAPS, {{7520.6f, 8250, 114.09f, 1, 1, 7, 1, -4.237f, "Dave"}}},
        {"finish1", "base:track_milk_run", GameMode::THRASH, {{8229.9f, 8250, 125.92f, 41 / 60.0f, 1, 6, 1, 6.177f, "Cass", 61.5f}}},
        {"lap2", "base:track_double_eight", GameMode::THREE_LAPS,
         {{7500.5f, 8250, 114.9f, 1, 0.728f, 6, 1, 1.027f, "Player 2"}, {7602.5f, 8250, 116.54f, 1, 1, 5, 1, -1.027f, "Player 1"}}},
        {"lap4", "base:track_double_eight", GameMode::THREE_LAPS,
         {{7514.1f, 8250, 114.64f, 1, 1, 7, 1, 0.3f, ""}, {7707.7f, 8250, 117.93f, 1, 1, 5, 1, 0.3f, ""}, {8262.9f, 9150, 123.3f, 1, 0.69f, 3, 1, 0.5f, ""}, {8356.8f, 9150, 125.1f, 1, 0.69f, 2, 1, -0.5f, ""}}},
    };
    for (const HudScene& scene : SCENES) {
        Hands ride(drawing, choose(scene.track, static_cast<int>(scene.players.size()), scene.mode), folder);
        const std::vector<RiderId> own(ride.race.ownRiders().begin(), ride.race.ownRiders().end());
        ride.race.stage = [&](World& world) {
            int other = 0;
            for (auto [id, rider] : world.riders) {
                const auto player = std::ranges::find(own, id) - own.begin();
                rider.name = player < std::ssize(own) ? std::format("Player {}", player + 1) : other++ == 0 ? scene.players[0].nearest : std::format("Other {}", other);
            }
            for (std::size_t i = 0; i < own.size(); i++) {
                setState(world, own[i], scene.players[i]);
            }
        };
        ride.race.hands = [&](const Rider& rider, std::size_t) { return roadInput(ride.world(), rider, 0); };
        ride.waitForStart();
        ride.go(8);
        savePicture(ride.look(1280, 960), std::format("{}/hud_{}.ppm", folder, scene.name));
    }
}

// The HUD with the original's pictures, with those of art/hud, and with the original's again: the player can switch during a race.
void testNewHudPictures(Drawing& drawing, const std::string& folder) {
    expect(drawing.hud_pictures.size() >= 12, "the pictures of art/hud are there");
    const fs::path mods = modsWith(folder, "row", R"(
        local PICTURES = { "turn_straight", "turn_back", "turn_left", "turn_left_sharp", "turn_right", "turn_right_sharp", "pickup_double_damage", "pickup_quad_damage", "hud_panel" }
        hud.add("row:all", function(view)
            for i, name in ipairs(PICTURES) do
                draw.picture("base:sprite_" .. name, 12 + (i - 1) % 5 * 70, 70 + math.floor((i - 1) / 5) * 70)
            end
        end)
    )");
    for (const int players : {1, 2}) {
        Hands ride(drawing, choose("base:track_milk_run", players), folder, 60, mods);
        ride.race.hands = [&](const Rider& rider, std::size_t) { return roadInput(ride.world(), rider, 0); };
        ride.waitForStart();
        ride.go(5);
        std::vector<Picture> looks;
        for (const GraphicsStyle style : {GraphicsStyle::ORIGINAL, GraphicsStyle::NEW, GraphicsStyle::ORIGINAL}) {
            ride.settings.graphics_style = static_cast<int>(style);
            ride.go(0);
            looks.push_back(ride.look(1920, 1080));
            savePicture(looks.back(), std::format("{}/new_hud_{}_{}.ppm", folder, players, looks.size()));
        }
        expect(looks[0].pixels != looks[1].pixels, "the switch shows the new pictures in the middle of a race");
        expect(looks[1].pixels != looks[2].pixels, "and takes them away again");
    }
}

// With the new graphics the HUD and the pause menu have the letters of the main game's menus.
void testNewLetters(Drawing& drawing, const std::string& folder) {
    for (const int players : {1, 2}) {
        Hands ride(drawing, choose("base:track_milk_run", players), folder);
        ride.settings.graphics_style = static_cast<int>(GraphicsStyle::NEW);
        ride.race.stage = [&](World& world) {
            const std::span<const RiderId> own = ride.race.ownRiders();
            for (std::size_t i = 0; i < own.size(); i++) {
                setState(world, own[i], {7520.6f, 8250, 114.09f, 1, 0.8f, 7, 1, 4.237f, "Big Jim", 61.5f});
            }
        };
        ride.race.hands = [&](const Rider& rider, std::size_t) { return roadInput(ride.world(), rider, 0); };
        ride.race.hit = {.kind = RideEventKind::CRASH};
        ride.waitForStart();
        ride.go(3);
        ride.race.has_hits = true;
        ride.go(0.2);
        ride.race.has_hits = false;
        ride.picture(std::format("letters_{}", players));
        ride.tap(SDL_SCANCODE_ESCAPE);
        ride.picture(std::format("letters_pause_{}", players));
        ride.clickRow("main.options");
        ride.picture(std::format("letters_options_{}", players));
    }
}

// The debug panel: everything it has can be clicked while the race goes on.
void testDebugPanel(Drawing& drawing, const std::string& folder) {
    RaceChoices choices = choose("base:track_milk_run", 1);
    choices.computer_riders.count = 4;
    choices.vehicles_per_km = 0.0f;
    choices.people_per_km = 0.0f;
    choices.police = PoliceChoice{};
    Hands ride(drawing, choices, folder);
    ride.settings.aspect_ratio = 1;
    drawing.renderer->setSettings(renderSettings(ride.settings));
    ride.waitForStart();
    ride.tap(DEBUG_KEY);
    DebugPanel* panel = ride.screen.debugPanel();
    expect(panel != nullptr, "F3 opens the debug panel");
    if (panel == nullptr) {
        return;
    }
    const World& world = ride.world();

    const auto rowOf = [&](const char* label_key) {
        const std::vector<MenuRow> rows = panel->rows();
        const auto found = std::ranges::find_if(rows, [&](const MenuRow& row) { return canBeSelected(row) && row.label == langText(label_key); });
        expect(found != rows.end(), label_key);
        const int row = static_cast<int>(found - rows.begin());
        panel->scrollTo(row);
        return row;
    };
    const auto openTab = [&](DebugTab tab) { ride.click(DebugPanel::tabRect(tab), 0.5f); };
    const auto press = [&](const char* label_key) { ride.click(panel->rowRect(rowOf(label_key)), 0.2f); };
    const auto slide = [&](const char* label_key, float part) {
        ride.click(DebugPanel::barRect(panel->rowRect(rowOf(label_key))), part);
        SDL_Event up = {};
        up.type = SDL_EVENT_MOUSE_BUTTON_UP;
        up.button.windowID = SDL_GetWindowID(ride.screen.windows()[0]->window());
        ride.send(up);
    };
    const auto choose_button = [&](const char* label_key, std::size_t number) {
        const int row = rowOf(label_key);
        ride.click(DebugPanel::choiceRectsOf(panel->rows()[static_cast<std::size_t>(row)], panel->rowRect(row))[number], 0.5f);
    };

    // The race goes on, and the keys ride.
    const std::uint32_t step = world.step;
    ride.key(SDL_SCANCODE_W, true);
    ride.go(3);
    ride.key(SDL_SCANCODE_W, false);
    expect(world.step > step + 50 && ride.speed() > 5, "the race goes on behind it, and the keys still ride");

    slide("race.weather.part.rain", 1);
    slide("race.weather.part.lightning", 0.5f);
    ride.key(SDL_SCANCODE_A, true);  // so the step is done again
    ride.go(1);
    ride.key(SDL_SCANCODE_A, false);
    expect(world.sky.weather.rain == 1 && std::abs(world.sky.weather.lightning - 0.5f) < 0.03f && world.sky.weather.snow == 0, "the weather changes, and stays so");
    slide("debug.sun_height", 0.3f);
    expect(std::abs(world.sky.sun_height + 36) < 1.1f, "the sun goes where one wants it");
    ride.picture("debug_sky");
    press("debug.weather.clear");
    expect(world.sky.weather == Weather{}, "and it is clear again");

    openTab(DEBUG_ROAD);
    slide("race.traffic", 0.5f);
    expect(world.rules.vehicles_per_km == 25 && world.race.vehicle_plan.step > 0 && world.race.vehicle_plan.step < 60, "there is more traffic from now on");
    press("debug.people.send");
    expect(world.people.size() == 1, "a person comes at once");
    press("debug.people.clear");
    expect(world.people.size() == 0, "and goes again");
    const std::size_t riders = world.riders.size();
    press("debug.police.send");
    ride.go(1);
    bool has_police = false;
    for (const auto [id, rider] : world.riders) {
        has_police = has_police || (rider.info.is_cop && rider.is_active);
    }
    expect(has_police, "the police come");
    choose_button("editor.red", 1);
    expect(world.signals.on == lightBit(LightKind::RED), "the signals have their switches here");
    ride.picture("debug_road");

    openTab(DEBUG_RIDERS);
    press("debug.riders.add_ten");
    ride.go(1);
    expect(world.riders.size() >= riders + 10, std::format("there are {} riders now, before there were {}", world.riders.size(), riders).c_str());
    slide("debug.rider.bike", 0.5f);
    expect(std::abs(healthOf(ride.rider()) - 50) < 3, "the bike has half its health");
    press("debug.weapon.all");
    expect(ride.rider().machine.weapon_count[Weapon::CHAIN] == 1 && ride.rider().machine.weapon_count[Weapon::TAZER] >= 1, "the player has all weapons");
    choose_button("debug.rider.computer", 1);
    ride.go(4);
    expect(ride.rider().control == RiderControl::COMPUTER, "the computer rides for the player");
    ride.picture("debug_riders");
    choose_button("debug.rider.computer", 0);
    choose_button("debug.rider", 1);
    press("debug.riders.remove");
    ride.go(0.5);
    expect(world.riders.find(ride.race.ownRiders()[0]) != nullptr && world.riders.size() >= riders + 9, "another rider can be taken away");

    openTab(DEBUG_GRAPHICS);
    choose_button("settings.graphics.sunlight", 0);
    expect(!ride.settings.has_sunlight && !drawing.renderer->settings().has_sunlight, "the settings count at once too");
    choose_button("settings.graphics.sunlight", 1);
    ride.picture("debug_graphics");
    for (const DebugTab tab : {DEBUG_SOUND, DEBUG_BUGS, DEBUG_GAME}) {
        openTab(tab);
        ride.picture(std::format("debug_tab_{}", static_cast<int>(tab)));
    }

    // The race stands still, and the keys are for the panel.
    openTab(DEBUG_SKY);
    ride.click(DebugPanel::keysRect(), 0.5f);
    ride.go(0.2);
    const std::uint32_t still = world.step;
    ride.tap(SDL_SCANCODE_DOWN);
    ride.tap(SDL_SCANCODE_RIGHT);
    ride.go(1);
    expect(world.step == still, "the race stands still when it should");
    expect(world.sky.sun_height > -36, "and the keys change what is chosen");
    ride.click(DebugPanel::keysRect(), 0.5f);
    ride.go(1);
    expect(world.step > still, "it goes on again");

    openTab(DEBUG_RACE);
    const TextId track = world.track;
    choose_button("race.track", 1);
    slide("race.computer_riders", 0);
    ride.picture("debug_race");
    press("debug.restart");
    ride.go(1);
    expect(!(world.track == track) && world.race.phase == RacePhase::COUNTDOWN && world.riders.size() == 1, "another race begins");
    expect(world.rules.vehicles_per_km == 25, "with the traffic that was set");
    ride.tap(DEBUG_KEY);
    expect(ride.screen.debugPanel() == nullptr, "F3 closes it");

    // Without the mouse: from the pause menu.
    ride.tap(SDL_SCANCODE_ESCAPE);
    ride.clickRow("main.options");
    ride.clickRow("race.pause.debug");
    panel = ride.screen.debugPanel();
    expect(panel != nullptr && panel->hasKeys() && ride.screen.menu() == nullptr, "the pause menu opens it too, for keys and gamepads");
    ride.tap(SDL_SCANCODE_ESCAPE);
    expect(ride.screen.debugPanel() == nullptr, "and Escape closes it");
    expect(drawing.renderer->stats().validation_messages == 0, "Vulkan has nothing to say");
}

// The sun, the night and the shadows, which the player can switch off.
void testLight(Drawing& drawing, const std::string& folder) {
    struct Place {
        const char* name;
        const char* track;
        int players;
    };
    for (const Place& place : {Place{"road", "base:track_milk_run", 1}, Place{"town", "base:track_bayside", 1}, Place{"two", "base:track_milk_run", 2}}) {
        RaceChoices choices = choose(place.track, place.players);
        choices.computer_riders.count = 8;
        choices.vehicles_per_km = 6;
        choices.people_per_km = 12;
        Hands ride(drawing, choices, folder);
        ride.settings.aspect_ratio = 1;
        ride.race.hands = [&](const Rider& rider, std::size_t) { return roadInput(ride.world(), rider, 0); };
        ride.waitForStart();
        ride.go(9);
        const auto look = [&](const char* name, bool has_sunlight, bool has_shadows, float sun_height) {
            ride.settings.has_sunlight = has_sunlight;
            ride.settings.has_shadows = has_shadows;
            drawing.renderer->setSettings(renderSettings(ride.settings));
            const_cast<World&>(ride.world()).sky.sun_height = sun_height;
            ride.go(0);
            Picture picture = ride.look(1280, 720);
            savePicture(picture, std::format("{}/light_{}_{}.ppm", folder, place.name, name));
            for (const auto& pass : drawing.renderer->stats().passes) {
                std::printf("      %s %s: %s %.2f ms\n", place.name, name, pass.name.c_str(), pass.gpu_ms);
            }
            return picture;
        };
        const Picture original = look("original", false, false, 45);
        const Picture day = look("day", true, true, 45);
        look("evening", true, true, 10);
        const Picture night = look("night", true, true, -24);
        if (place.players == 1) {  // towards the light, with the moon's stars
            Scene around;
            around.background.panorama.strips = drawing.uploaded.sky;
            for (const float sun_height : {12.0f, -24.0f}) {
                around.sunlight = sunlightAt(sun_height);
                View view;
                view.scene = &around;
                view.camera.forward = around.sunlight.to_light;
                const ImageId image = drawing.renderer->addImage(1280, 720);
                const Frame frame = {{}, image, {view}, nullptr};
                drawing.renderer->draw({&frame, 1});
                savePicture(drawing.renderer->readImage(image), std::format("{}/light_{}_disc{}.ppm", folder, place.name, sun_height));
                drawing.renderer->remove(image);
            }
        }
        expect(original.pixels != day.pixels && day.pixels != night.pixels, "the light changes the picture");
        expect(drawing.renderer->stats().validation_messages == 0, "Vulkan has nothing to say");
    }
}

// A race made with a few clicks, and ridden.
void testOwnRace(Drawing& drawing, const std::string& folder) {
    const fs::path mods = fs::path(folder) / "race_mods";
    testRaceWindow(drawing, Hands::startSettings(), mods, folder);
    std::vector<std::string> problems;
    const std::vector<Mod> own = orderMods(readMods(mods, problems), problems);
    useWorlds(drawing, worldsOf(own));
    const std::vector<CustomRace> races = racesOf(worldsOf(own));
    expect(problems.empty() && races.size() == 1, "the game reads the race");
    if (races.empty()) {
        return;
    }
    RaceChoices choices = choose(races[0].id.text().c_str());
    choices.computer_riders = {races[0].race.riders.value_or(0), 0.5f, races[0].race.aggression.value_or(1)};
    choices.players[0].weapon = Weapon::NUNCHAKU;
    Hands ride(drawing, choices, folder, 60, {}, {}, nullptr, own);
    expect(ride.rider().body.attack.selected == Weapon::NUNCHAKU, "he begins with the weapon he has chosen");
    ride.waitForStart();
    ride.go(8);
    expect(ride.speed() >= 0 && ride.world().rules.computer_riders.aggression == 2, "and the race runs, with fierce riders");
    savePicture(ride.look(1280, 720), folder + "/own_race.ppm");
}

// A model that says by the names of its objects what turns, shines, blinks and smokes: in the World Editor and in a race.
void testNamedParts(Drawing& drawing, const std::string& folder) {
    const fs::path mods = fs::path(folder) / "named_mods";
    fs::remove_all(mods);
    fs::create_directories(mods / "park" / "models");
    constexpr const char* DOWN = R"(,"rotation":[0.70710678,0,0,0.70710678])";
    const std::vector<TestNode> tower = {{"tower", -1, {-1, 0, 0}, 5},
                                         {"tower_collision", -1, {-1, 0, 0}, 5},
                                         {"animation_head", -1, {0, 6, 0}, 1.5f, R"(,"extras":{"speed":45,"axis":"up"})"},
                                         {"beam_spotlight", 2, {0, 0, 0.5f}, 0, std::string(R"(,"extras":{"reach":60,"angle":12})") + R"(,"rotation":[0.8660254,0,0,0.5])"},
                                         {"door_spotlight", -1, {-3, 5, 0}, 0.3f, DOWN},
                                         {"left_redblink", -1, {4, 3, 0}, 0.3f},
                                         {"right_greenblink", -1, {-4, 3, 0}, 0.3f},
                                         {"window_glow", -1, {0, 2, 0}, 1, R"(,"extras":{"color":"#40a0ff"})"},
                                         {"chimney_particleEmitter", -1, {2, 6, 0}, 0},
                                         {"wire_particleEmitter", -1, {-2, 4, 0}, 0, R"(,"extras":{"effect":"sparks"})"}};
    writeModFile(mods / "park" / "mod.json", R"({"id": "park", "version": 1, "name": "Park", "kind": "gameplay"})");
    writeModFile(mods / "park" / "models" / "model_tower.glb", movingGlb(tower, ""));
    const TrackPlace start = drawing.assets.tracks.find(*TextId::parse("base:track_milk_run"))->start;
    const std::optional<GroundSample> ground = groundNear(drawing.assets.world, start.x, start.y, 0);
    const Vec3f road = {start.x, start.y, ground ? ground->height : 0};
    const float ahead = 35, left = 9;
    const Vec3f place = {road.x + ahead * std::cos(start.heading) - left * std::sin(start.heading), road.y + ahead * std::sin(start.heading) + left * std::cos(start.heading), road.z};
    // It looks back at whoever rides there.
    writeModFile(mods / "park" / "world.json", std::format(R"({{"props": [{{"model": "park:model_tower", "place": [{:.3f}, {:.3f}, {:.3f}], "turn": [0, 0, {:.1f}]}}]}})", place.x, place.y, place.z,
                                                           start.heading * 180 / PI + 180));
    {
        EditorHands hands(drawing, Hands::startSettings(), mods, folder + "/named_editor_");
        hands.editor.camera().lookFrom({place.x, place.y, place.z + 3}, 22, start.heading, -0.2f);
        hands.go(3);
        const Picture day = hands.picture("day");
        hands.press(WorldEditor::TIME, 0.95f);
        hands.go(1.2);
        const Picture night = hands.picture("night");
        hands.go(0.5);
        expect(night.pixels != day.pixels && night.pixels != hands.picture("night_later").pixels, "it blinks, turns and smokes in the World Editor");
    }
    std::vector<std::string> problems;
    const std::vector<Mod> own = orderMods(readMods(mods, problems), problems);
    expect(problems.empty() && worldsOf(own).size() == 1, "the game reads the mod");
    useWorlds(drawing, worldsOf(own));
    const auto lights = drawing.assets.object_lights.find(*TextId::parse("park:model_tower"));
    expect(lights != drawing.assets.object_lights.end() && lights->second.size() == 5, "its lights are those of the file");
    {
        RaceChoices choices = choose("base:track_milk_run");
        choices.computer_riders.count = 0;
        choices.vehicles_per_km = 0;
        Hands ride(drawing, choices, folder, 60, {}, {}, nullptr, own);
        ride.waitForStart();
        ride.go(3);
        savePicture(ride.look(1280, 720), folder + "/named_race_day.ppm");
        for (int i = 0; i < 3; i++) {
            const_cast<World&>(ride.world()).sky.sun_height = -0.5f;
            ride.go(0.7);
            savePicture(ride.look(1280, 720), std::format("{}/named_race_night_{}.ppm", folder, i));
        }
    }
    useWorlds(drawing, {});
    expect(!drawing.assets.object_lights.contains(*TextId::parse("park:model_tower")), "and gone with the mod");
}

// What has been made in the World Editor, in a race.
void testWorld(Drawing& drawing, const std::string& folder) {
    const fs::path mods = fs::path(folder) / "world_mods";
    testWorldEditor(drawing, Hands::startSettings(), mods, folder);
    testEditorMouse(drawing, Hands::startSettings(), fs::path(folder) / "world_mouse_mods", folder);

    std::vector<std::string> problems;
    const std::vector<Mod> own = orderMods(readMods(mods, problems), problems);
    expect(problems.empty() && worldsOf(own).size() == 2, "the game reads both mods");
    const std::uint32_t original = checksumOf(raceContent(drawing.assets));
    useWorlds(drawing, worldsOf(own));
    expect(checksumOf(raceContent(drawing.assets)) != original && drawing.roads.size() == 1, "the race's world has what the mod adds");
    RaceChoices choices = choose("my_world:road_1");
    choices.computer_riders.count = 3;
    std::shared_ptr<const Replay> replay;
    {
        Hands ride(drawing, choices, folder, 60, {}, {}, nullptr, own);
        ride.waitForStart();
        savePicture(ride.look(1280, 720), folder + "/world_ride_start.ppm");
        ride.key(SDL_SCANCODE_UP, true);
        ride.go(2);
        savePicture(ride.look(1280, 720), folder + "/world_ride.ppm");
        ride.go(6);
        ride.key(SDL_SCANCODE_UP, false);
        expect(ride.speed() > 5, "one rides over the new road");
        std::optional<Replay> taken = ride.race.takeReplay();
        expect(taken && taken->mods.size() == 2 && taken->mods[1].files.size() == 2, "its replay has both worlds with their model, and no scripts");
        replay = std::make_shared<const Replay>(std::move(*taken));
    }
    std::string problem;
    useWorlds(drawing, {});
    expect(checksumOf(raceContent(drawing.assets)) == original && drawing.roads.empty(), "without the mod nothing of it is left");
    expect(ReplayRace::open(drawing.assets, replay, ReplayPart::WHOLE_RACE, {}, problem) == nullptr, "a replay doesn't run in the wrong world");
    problem.clear();
    useWorlds(drawing, worldsOf(replay->mods));
    const std::unique_ptr<ReplayRace> again = ReplayRace::open(drawing.assets, replay, ReplayPart::WHOLE_RACE, {}, problem);
    expect(again != nullptr, ("the replay can be watched " + problem).c_str());
    useWorlds(drawing, {});
}

// What has been made in the Animation Maker, on riders and people of a race.
void testMadeAnimation(Drawing& drawing, const std::string& folder) {
    const fs::path mods = fs::path(folder) / "animation_mods";
    const std::uint32_t original = checksumOf(raceContent(drawing.assets));
    testAnimationMaker(drawing, Hands::startSettings(), mods, folder);
    expect(checksumOf(raceContent(drawing.assets)) == original, "the Animation Maker leaves the game as it was");
    fs::create_directories(mods / "player");
    writeModFile(mods / "player" / "mod.json", R"({"id": "player", "version": 1, "name": "Player", "kind": "gameplay"})");
    writeModFile(mods / "player" / "main.lua", "events.onStep(function() for _, r in ipairs(race.riders()) do if not r.animation() then r.playAnimation('my_animations:big_wave') end end end)");
    std::vector<std::string> problems;
    const std::vector<Mod> own = orderMods(readMods(mods, problems), problems);
    expect(problems.empty() && own.size() == 2, "the game reads both mods");
    RaceChoices choices = choose("base:track_milk_run");
    choices.computer_riders.count = 3;
    useReplacements(drawing, own);
    {
        Hands ride(drawing, choices, folder, 60, {}, {}, nullptr, own);
        ride.race.hands = [&](const Rider& rider, std::size_t) { return roadInput(ride.world(), rider, 0); };
        ride.waitForStart();
        ride.go(3);
        expect(ride.race.problem().empty(), ride.race.problem().empty() ? "the mod loads" : ride.race.problem().c_str());
        expect(ride.rider().gesture.kind.text() == "my_animations:big_wave", "he makes the movement");
        for (int i = 0; i < 4; i++) {
            ride.go(0.2);
            savePicture(ride.look(1280, 720), std::format("{}/ride-{}.ppm", folder, i));
        }
    }
    useReplacements(drawing, {});
}

// Where most street lamps stand beside the first part of the road.
std::string litTrack(const Drawing& drawing) {
    std::string track_id;
    std::ptrdiff_t most = 0;
    for (const auto& [id, track] : raceContent(drawing.assets).tracks) {
        std::ptrdiff_t count = 0;
        for (const WorldCell& cell : drawing.assets.world.cells) {
            count += std::ranges::count_if(cell.scenery, [&](const SceneryItem& item) {
                const auto& start = track.path->start_place;
                return item.is_here && item.model.text().find("street_lamp") != std::string::npos && std::hypot(item.position.x - start.x, item.position.y - start.y) < 400;
            });
        }
        if (count > most) {
            most = count;
            track_id = id.text();
        }
    }
    std::printf("      %s has %d street lamps near its start\n", track_id.c_str(), static_cast<int>(most));
    return track_id;
}

// The bikes' files, the Object Editor, and the lights that it has put on them in a race.
void testLights(Drawing& drawing, const std::string& folder) {
    const std::string objects = folder + "/objects";
    fs::remove_all(objects);
    const std::uint32_t before = checksumOf(raceContent(drawing.assets));
    useObjectFiles(drawing.assets, objects);  // writes them
    useObjectFiles(drawing.assets, objects);  // reads them
    expect(checksumOf(raceContent(drawing.assets)) == before, "the bikes ride exactly as before with their files");
    expect(fs::exists(objects + "/bike_dumoto_500.json"), "each bike has a file");

    std::vector<ObjectLight> blimp_lights;
    {
        ObjectEditor editor(drawing, Hands::startSettings(), objects, nullptr);
        expect(editor.hasWindow() && !editor.isDone(), "the Object Editor opens");
        Uint64 now = SDL_NS_PER_SECOND;
        const auto go = [&](double seconds) {
            for (const Uint64 end = now + static_cast<Uint64>(seconds * 1e9); now < end;) {
                reportAlive();
                now += SDL_NS_PER_SECOND / 60;
                editor.draw(now);
            }
        };
        const auto picture = [&](const char* name) {
            const ImageId image = drawing.renderer->addImage(1280, 720);
            Frame frame = editor.frame(1280, 720);
            frame.window = {};
            frame.image = image;
            expect(drawing.renderer->draw({&frame, 1}) == DrawResult::DRAWN, "a picture is drawn");
            savePicture(drawing.renderer->readImage(image), std::format("{}/editor_{}.ppm", folder, name));
            drawing.renderer->remove(image);
            editor.frame();
        };
        const auto mouse = [&](SDL_FPoint at, Uint32 type, Uint8 button = 0) {
            int width = 0, height = 0;
            SDL_GetWindowSize(editor.window().window(), &width, &height);
            const float scale = static_cast<float>(height) / SCREEN_HEIGHT;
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
        };
        const auto click = [&](SDL_FPoint at, Uint8 button = SDL_BUTTON_LEFT) {
            mouse(at, SDL_EVENT_MOUSE_MOTION);
            mouse(at, SDL_EVENT_MOUSE_BUTTON_DOWN, button);
            mouse(at, SDL_EVENT_MOUSE_BUTTON_UP, button);
        };
        const auto press = [&](int button) {
            const SDL_FRect rect = ObjectEditor::buttonRect(button);
            click({rect.x + rect.w / 2, rect.y + rect.h / 2});
        };
        const auto chooseKind = [&](LightKind kind) {
            for (int i = 0; i < LIGHT_KIND_COUNT && editor.kind() != kind; i++) {
                press(ObjectEditor::BUTTON_KIND);
            }
        };
        const auto turnTo = [&](float heading) {
            constexpr float RADIANS_EACH_UNIT = 0.007f;
            const SDL_FPoint from = {1000, 900};
            mouse(from, SDL_EVENT_MOUSE_MOTION);
            mouse(from, SDL_EVENT_MOUSE_BUTTON_DOWN, SDL_BUTTON_LEFT);
            const SDL_FPoint to = {from.x - std::remainder(heading - editor.heading(), 6.2831853f) / RADIANS_EACH_UNIT, from.y};
            mouse(to, SDL_EVENT_MOUSE_MOTION);
            mouse(to, SDL_EVENT_MOUSE_BUTTON_UP, SDL_BUTTON_LEFT);
        };
        go(0.5);
        expect(editor.lamps().size() == 2, "a bike has a head lamp and a tail light at first");
        picture("first");
        const ObjectLight old_head = editor.lamps()[0], old_tail = editor.lamps()[1];
        const SDL_FRect halo_button = ObjectEditor::buttonRect(ObjectEditor::BUTTON_HALO);
        press(ObjectEditor::BUTTON_HALO);
        picture("halo");
        turnTo(2.6f);
        press(ObjectEditor::BUTTON_PLACE);
        go(0.5);
        click(editor.onScreen(old_tail.position).value_or(SDL_FPoint{}));
        expect(editor.lamps().size() == 3 && editor.lamps().back().halo == 1.5f, "a light gets the halo that is chosen");
        click({halo_button.x + halo_button.w / 2, halo_button.y + halo_button.h / 2}, SDL_BUTTON_RIGHT);
        press(ObjectEditor::BUTTON_CLEAR);
        expect(editor.lamps().empty(), "all lights come off");
        for (const auto& [old, name] : {std::pair(old_head, "head"), std::pair(old_tail, "tail")}) {
            turnTo(old.kind == LightKind::HEAD ? 0.6f : 2.6f);
            const float heading = editor.heading();
            chooseKind(old.kind);
            press(ObjectEditor::BUTTON_PLACE);
            go(0.5);
            expect(editor.heading() == heading, "the camera stays where it is");
            const std::optional<SDL_FPoint> at = editor.onScreen(old.position);
            expect(at.has_value(), "the place is in the picture");
            mouse(*at, SDL_EVENT_MOUSE_MOTION);
            picture(name);
            const std::size_t count = editor.lamps().size();
            click(*at);
            expect(editor.lamps().size() == count + 1 && editor.lamps().back().kind == old.kind, "a click puts the light on the bike");
            if (editor.lamps().size() == count + 1) {
                expect(RR_vec3Length(RR_vec3Sub(editor.lamps().back().position, old.position)) < 0.12f, "where the mouse is");
            }
        }
        const std::optional<SDL_FPoint> at = editor.onScreen(editor.lamps().back().position);
        click(*at, SDL_BUTTON_RIGHT);
        expect(editor.lamps().size() == 1, "a right click takes it off");
        press(ObjectEditor::BUTTON_OBJECT);
        go(0.2);
        picture("next");
        // A car and a street lamp, and nearer to it with the wheel.
        press(ObjectEditor::BUTTON_GROUP);
        go(0.2);
        expect(editor.group() == 1 && editor.lamps().size() >= 4, "a car has its lights");
        picture("car");
        {
            const ObjectLight tail = *std::ranges::find(editor.lamps(), LightKind::TAIL, &ObjectLight::kind);
            press(ObjectEditor::BUTTON_CLEAR);
            turnTo(2.9f);
            press(ObjectEditor::BUTTON_PAIRS);
            chooseKind(LightKind::TAIL);
            press(ObjectEditor::BUTTON_PLACE);
            press(ObjectEditor::BUTTON_SIZE);
            press(ObjectEditor::BUTTON_SIZE);
            click(*editor.onScreen(tail.position));
            expect(editor.lamps().size() == 2, "both sides get a light");
            if (editor.lamps().size() == 2) {
                const ObjectLight one = editor.lamps()[0], other = editor.lamps()[1];
                const Model& car = *drawing.assets.models.find(editor.object());
                expect(one.position.x == other.position.x && one.position.z == other.position.z && std::abs(one.position.y + other.position.y - car.lowest.y - car.highest.y) < 0.001f, "at the same place on each");
                expect(one.glow == 2 && other.glow == 2, "with the chosen glow");
                picture("pair");
                click(*editor.onScreen(one.position));
                expect(editor.lamps().empty(), "a click picks both up");
                click(*editor.onScreen(one.position), SDL_BUTTON_RIGHT);
                expect(editor.lamps().size() == 2, "and a right click puts them back");
            }
            press(ObjectEditor::BUTTON_PAIRS);
        }
        press(ObjectEditor::BUTTON_GROUP);
        go(0.2);
        expect(editor.group() == 2 && editor.lamps().size() == 1, "a street lamp has its light");
        picture("street");
        for (int i = 0; i < 9; i++) {
            const Model& model = *drawing.assets.models.find(editor.object());
            float widest = 0, at = 0;  // where the lamp head is
            for (const Vertex& vertex : model.levels.front().vertices) {
                const float aside = std::hypot(vertex.position.x, vertex.position.y);
                if (vertex.position.z > model.highest.z * 0.7f && aside > widest) {
                    widest = aside, at = vertex.position.z;
                }
            }
            std::printf("      %s: top %.2f, widest %.2f at %.2f, light %.2f\n", editor.object().text().c_str(), model.highest.z, widest, at, editor.lamps().empty() ? 0 : editor.lamps()[0].position.z);
            picture(std::format("street{}", i).c_str());
            press(ObjectEditor::BUTTON_OBJECT);
        }
        const TextId lamp = editor.object();
        const ObjectLight light = editor.lamps()[0];
        press(ObjectEditor::BUTTON_CLEAR);
        press(ObjectEditor::BUTTON_INSIDE);
        chooseKind(LightKind::GLOW);
        press(ObjectEditor::BUTTON_PLACE);
        const Vec3f on_it = RR_vec3Sub(light.position, {0, 0, 0.4f});  // the light itself is over the top
        mouse(*editor.onScreen(on_it), SDL_EVENT_MOUSE_MOTION);
        SDL_Event wheel = {};
        wheel.type = SDL_EVENT_MOUSE_WHEEL;
        wheel.wheel.y = 8;
        editor.handleEvent(wheel);
        picture("near");
        click(*editor.onScreen(on_it));
        expect(editor.lamps().size() == 1, "a glow goes in it");
        if (editor.lamps().empty()) {
            return;
        }
        expect(RR_vec3Distance(editor.lamps()[0].position, on_it) < 0.6f, "near the mouse");
        std::printf("      %s: %.2f %.2f %.2f, was %.2f %.2f %.2f\n", lamp.text().c_str(), editor.lamps()[0].position.x, editor.lamps()[0].position.y, editor.lamps()[0].position.z, light.position.x, light.position.y, light.position.z);
        press(ObjectEditor::BUTTON_GROUP);
        go(0.2);
        picture("other");
        const auto showObject = [&](ModelNumber number) {
            for (int i = 0; i < 250 && editor.object() != baseId(number); i++) {
                press(ObjectEditor::BUTTON_OBJECT);
            }
            expect(editor.object() == baseId(number), "it is in the editor");
        };
        for (const auto& [number, count] : {std::pair(MODEL_TRAFFIC_SIGN_TRAILER, 10), {MODEL_TRAFFIC_LIGHT_ARM_DOUBLE, 12}, {MODEL_TRAFFIC_LIGHT_ARM, 6}, {MODEL_TRAFFIC_LIGHT_POLE, 6}, {MODEL_BARRICADE_ORANGE_LAMP, 2}, {MODEL_RAILROAD_CROSSING, 4}}) {
            showObject(number);
            expect(editor.lamps().size() == static_cast<std::size_t>(count) && isSignal(editor.lamps()[0].kind), "a signal has its lamps");
            turnTo(number == MODEL_TRAFFIC_SIGN_TRAILER ? 0.3f : -1.2f);
            picture(std::format("signal{}", static_cast<int>(number)).c_str());
        }
        // A red and a green glow on the blimp.
        showObject(MODEL_BLIMP);
        press(ObjectEditor::BUTTON_CLEAR);
        press(ObjectEditor::BUTTON_INSIDE);
        chooseKind(LightKind::GLOW);
        for (int i = 0; i < 6; i++) {
            press(ObjectEditor::BUTTON_SIZE);
        }
        const Vec3f top = {0, 0, drawing.assets.models.find(editor.object())->highest.z * 0.8f};
        for (const auto& [presses, across] : {std::pair(1, -80.0f), {3, 80.0f}}) {
            for (int i = 0; i < presses; i++) {
                press(ObjectEditor::BUTTON_COLOR);
            }
            press(ObjectEditor::BUTTON_PLACE);
            const SDL_FPoint middle = *editor.onScreen(top);
            click({middle.x + across, middle.y});
        }
        go(0.1);
        picture("blimp");
        press(ObjectEditor::BUTTON_INSIDE);
        expect(editor.lamps().size() == 2 && editor.lamps()[0].color.red > 200 && editor.lamps()[0].color.green < 60 && editor.lamps()[1].color.green > 200 && editor.lamps()[1].color.red < 60, "a red and a green glow");
        blimp_lights.assign(editor.lamps().begin(), editor.lamps().end());
        while (editor.nextColor() != LightColor()) {
            press(ObjectEditor::BUTTON_COLOR);
        }
        // This one's model lies across.
        showObject(MODEL_DUMP_TRUCK);
        const std::vector<ObjectLight> own(editor.lamps().begin(), editor.lamps().end());
        expect(own.size() == 6 && own[0].turn == 90 && own[0].position.y > 5, "the dump truck shines ahead");
        turnTo(1.2f);
        picture("dump_truck");
        press(ObjectEditor::BUTTON_CLEAR);
        press(ObjectEditor::BUTTON_PAIRS);
        chooseKind(LightKind::HEAD);
        press(ObjectEditor::BUTTON_PLACE);
        click(*editor.onScreen(own[0].position));
        expect(editor.lamps().size() == 2 && editor.lamps()[0].turn == 90 && editor.lamps()[1].turn == 90 && editor.lamps()[0].position.y == editor.lamps()[1].position.y &&
                   editor.lamps()[0].position.x * editor.lamps()[1].position.x < 0,
               "a pair of head lamps goes on its front");
        picture("dump_truck_pair");
        press(ObjectEditor::BUTTON_PAIRS);
        press(ObjectEditor::BUTTON_CLEAR);
        press(ObjectEditor::BUTTON_CLEAR);
        expect(editor.lamps().size() == own.size(), "a second click brings its own lights back");
        press(ObjectEditor::BUTTON_IGNORE);
        picture("ignoring");
        expect(drawing.assets.ignore_light.contains(editor.object()), "it ignores the light");
        press(ObjectEditor::BUTTON_GROUP);
        go(0.2);
        expect(editor.group() == 4 && editor.windowCount() > 0, "a building with windows");
        for (int i = 0; i < 12; i++) {
            go(0.1);
            picture(std::format("building{}", i).c_str());
            std::printf("      %s: %d windows\n", editor.object().text().c_str(), static_cast<int>(editor.windowCount()));
            press(ObjectEditor::BUTTON_OBJECT);
        }
        for (int i = 0; i < 315 && editor.object().text().find("apartment_3s") == std::string::npos; i++) {
            press(ObjectEditor::BUTTON_OBJECT);
        }
        go(0.1);
        picture("apartment");
        const std::size_t windows = editor.windowCount();
        press(ObjectEditor::BUTTON_CLEAR);
        expect(windows > 0 && editor.windowCount() == 0, "all windows go out");
        press(ObjectEditor::BUTTON_WINDOW);
        click({1000, 520});
        mouse({1100, 640}, SDL_EVENT_MOUSE_MOTION);
        picture("marking");
        click({1100, 640});
        expect(editor.windowCount() == 1, "two clicks mark a window");
        picture("marked");
        click({1100, 640}, SDL_BUTTON_RIGHT);
        click({1050, 580}, SDL_BUTTON_RIGHT);
        expect(editor.windowCount() == 0, "a right click takes it off");
        press(ObjectEditor::BUTTON_WINDOW);
        click({1000, 520});
        click({1100, 640});
        press(ObjectEditor::BUTTON_BACK);
        expect(editor.isDone(), "Back ends it");
    }
    const ObjectLights edited = drawing.assets.object_lights;
    const auto windowsOf = [&drawing] {
        std::size_t count = 0;
        for (const auto& [id, windows] : drawing.assets.windows) {
            count += windows.windows.size();
        }
        return count;
    };
    const std::size_t windows_before = windowsOf();
    useObjectFiles(drawing.assets, objects);
    expect(std::ranges::equal(edited, drawing.assets.object_lights, [](const auto& a, const auto& b) { return a.first == b.first && a.second.size() == b.second.size(); }), "the lights are saved");
    expect(std::ranges::equal(blimp_lights, drawing.assets.object_lights.at(baseId(MODEL_BLIMP)), {}, &ObjectLight::color, &ObjectLight::color), "with their colours");
    expect(windowsOf() == windows_before, "and the windows");
    updateWindows(drawing);
    expect(checksumOf(raceContent(drawing.assets)) == before, "and nothing else has changed");
    expect(drawing.assets.ignore_light.size() == 1, "what ignores the light is saved");

    const std::string track_id = litTrack(drawing);
    RaceChoices choices = choose(track_id.c_str(), 1);
    choices.computer_riders.count = 8;
    Hands ride(drawing, choices, folder);
    ride.settings.aspect_ratio = 1;
    ride.settings.has_sunlight = ride.settings.has_shadows = true;
    ride.race.hands = [&](const Rider& rider, std::size_t) { return roadInput(ride.world(), rider, 0); };
    ride.waitForStart();
    ride.go(6);
    drawing.renderer->setSettings(renderSettings(ride.settings));
    const auto look = [&](const char* name) {
        const Picture picture = ride.look(1280, 720);
        savePicture(picture, std::format("{}/lights_{}.ppm", folder, name));
        for (const auto& pass : drawing.renderer->stats().passes) {
            std::printf("      %s: %s %.2f ms\n", name, pass.name.c_str(), pass.gpu_ms);
        }
        return picture;
    };
    const auto at_height = [&](float sun_height) { const_cast<World&>(ride.world()).sky.sun_height = sun_height; };
    // Nobody has switched anything: the lamps go with the light.
    const auto lampCount = [&] {
        ride.go(0.1);
        const View view = ride.screen.frame(0, 1280, 720).views[0];
        const auto shines = [](const Light& light) { return light.brightness > 0; };
        return std::ranges::count_if(view.scene->lights, shines) + std::ranges::count_if(view.only_here->lights, shines);
    };
    Weather& weather = const_cast<World&>(ride.world()).sky.weather;
    at_height(45);
    expect(lampCount() == 0, "by day no lamp shines");
    const Weather bright = std::exchange(weather, Weather{.clouds = 1, .darkness = 0.75f});
    ride.go(8);  // weather comes and goes slowly
    expect(lampCount() > 0, "in a dark storm they shine by themselves");
    look("storm");
    weather = bright;
    ride.go(8);
    expect(lampCount() == 0, "and no more when it is over");
    at_height(-24);
    expect(lampCount() > 0, "at night they do too");
    ride.tap(LIGHTS_KEY);
    expect(lampCount() == 0, "F4 switches them off");
    const Picture dark = look("off");
    ride.tap(LIGHTS_KEY);
    ride.go(0.1);
    const Picture lit = look("on");
    const_cast<World&>(ride.world()).race.pickups.push_back({PickupKind::REPAIR, RR_vec3Add(ride.rider().machine.body.pos, RR_vec3Scale(ride.rider().machine.body.axes.x, 25))});
    ride.go(0.1);
    look("pickup");
    expect(dark.pixels != lit.pixels && ride.rider().has_lights, "and on again");
    expect(ride.world().road_lights.vehicles && ride.world().road_lights.street_lamps, "those of cars and streets too");
    for (int i = 1; i <= 4; i++) {
        ride.go(3);
        look(std::format("later{}", i).c_str());
    }
    expect(ride.world().road_lights.windows, "the windows are lit");
    expect(ride.world().signals.on == 0, "but no signal, as those are for mods");
    const_cast<World&>(ride.world()).sky.weather.fog_clouds = 1;
    for (int i = 1; i <= 4; i++) {
        ride.go(3);
        look(std::format("fog{}", i).c_str());
    }
    const_cast<World&>(ride.world()).sky.weather.fog_clouds = 0;
    at_height(45);
    ride.go(0.1);
    look("day");
    ride.tap(LIGHTS_KEY);
    expect(!ride.rider().has_lights, "and off");
}

// The example mod switches the signals: pictures of those that the bike comes to.
// The boards with an arrow that runs: the lamps run with it.
void testArrows(Drawing& drawing, const std::string& folder) {
    const TextId id = baseId(MODEL_TRAFFIC_SIGN_TRAILER);
    const Model& model = *drawing.assets.models.find(id);
    int running = 0;
    for (const auto& [texture_id, texture] : drawing.assets.textures) {
        if (const PictureRun run = runOf(texture); run.runs()) {
            std::printf("      %s runs by %.3f %.3f\n", texture_id.text().c_str(), run.u, run.v);
            running++;
        }
    }
    expect(running == 1, "of all pictures only the arrow runs, the others blink");
    const RunningLights lights(usualLights(id, model, drawing.assets.textures), model, drawing.assets.textures);
    const std::vector<ObjectLight> first(lights.at(0).begin(), lights.at(0).end());
    expect(first.size() == 10 && std::ranges::equal(first, usualLights(id, model, drawing.assets.textures), {}, [](const ObjectLight& light) { return light.position.y; }, [](const ObjectLight& light) { return light.position.y; }), "at first they are where they were put");
    const RunningLights beside({{LightKind::RED, {0.2f, 0.9f, 1}}, {LightKind::RED, {3, 0.9f, 5.3f}}}, model, drawing.assets.textures);
    expect(std::ranges::equal(beside.at(0), beside.at(0.2), {}, [](const ObjectLight& light) { return light.position.y; }, [](const ObjectLight& light) { return light.position.y; }) && beside.at(0.2).size() == 2, "and what isn't on the board stays");
    const ImageId image = drawing.renderer->addImage(1280, 720);
    for (int i = 0; i < 6; i++) {
        Scene scene;
        scene.seconds = 0.001 + i * 0.066;
        scene.sunlight = sunlightAt(-24);
        Instance board;
        board.model = drawing.uploaded.model(id);
        scene.instances.push_back(board);
        std::vector<Light> shown;
        addSignals(scene.lights, lights.at(scene.seconds), {{}, {}, model.lowest.z}, 1, lightBit(LightKind::ARROW));
        std::printf("      after %.3f s:", scene.seconds);
        for (const Light& light : scene.lights) {
            std::printf(" (%.2f %.2f %.2f)", light.position.x, light.position.y, light.position.z);
        }
        std::puts("");
        for (const float side : {-1.0f, 1.0f}) {
            Frame frame;
            frame.image = image;
            View view;
            view.scene = &scene;
            view.camera.eye = {side * 11, 0, 5};
            view.camera.forward = {-side, 0, 0};
            frame.views.push_back(view);
            expect(drawing.renderer->draw({&frame, 1}) == DrawResult::DRAWN, "a picture is drawn");
            savePicture(drawing.renderer->readImage(image), std::format("{}/arrow_{}_{}.ppm", folder, side < 0 ? "a" : "b", i));
        }
    }
    drawing.renderer->remove(image);
}

void testSignals(Drawing& drawing, const std::string& folder) {
    const Content content = raceContent(drawing.assets);
    // Which track passes the most traffic lights soon after its start.
    const auto isTrafficLight = [](const StandingThing& thing) { return thing.model.text().find("traffic_light") != std::string::npos; };
    constexpr std::size_t FIRST = 40;  // nodes of its path
    std::string track_id;
    std::ptrdiff_t most = 0;
    for (const auto& [id, track] : content.tracks) {
        const std::span nodes = std::span(track.path->nodes).first(std::min(track.path->nodes.size(), FIRST));
        const std::ptrdiff_t count = std::ranges::count_if(content.things->standing, [&](const StandingThing& thing) {
            return isTrafficLight(thing) && std::ranges::any_of(nodes, [&](const PathNode& node) { return std::hypot(thing.position.x - node.pos.x, thing.position.y - node.pos.y) < 25; });
        });
        if (count > most) {
            most = count;
            track_id = id.text();
        }
    }
    std::printf("      %s has %d traffic lights near its start\n", track_id.c_str(), static_cast<int>(most));
    RaceChoices choices = choose(track_id.c_str(), 1);
    choices.computer_riders.count = 1;
    choices.sun_height = -24;
    choices.weather->fog_clouds = 0.4f;
    Hands ride(drawing, choices, folder);
    ride.settings.aspect_ratio = 1;
    ride.settings.has_sunlight = ride.settings.has_shadows = true;
    // As the host of an online race would run it.
    std::vector<std::string> problems;
    std::vector<Mod> mods = readMods(fs::path(PORT_FOLDER) / "mods", problems);
    std::erase_if(mods, [](const Mod& mod) { return mod.info.id != "base" && mod.info.id != "example_signals"; });
    const std::unique_ptr<RaceScripts> scripts = makeLuaScripts();
    std::string error;
    World& world = const_cast<World&>(ride.world());
    expect(mods.size() == 2 && scripts->load(orderMods(mods, problems), world, error) && error.empty(), error.c_str());
    scripts->onRaceStart(world);
    ride.race.hands = [&](const Rider& rider, std::size_t) {
        scripts->onStep(world);
        return roadInput(ride.world(), rider, 0);
    };
    ride.waitForStart();
    drawing.renderer->setSettings(renderSettings(ride.settings));
    const Signals& signals = ride.world().signals;
    expect((signals.on & lightBit(LightKind::ARROW)) != 0 && signals.of_things.size() > 100, "the mod switches the signals");
    int pictures = 0;
    for (int i = 0; i < 900 && pictures < 6; i++) {
        ride.go(0.1);
        const Body& bike = ride.rider().machine.body;
        std::uint32_t number = 0;
        for (const StandingThing& thing : content.things->standing) {
            const Vec3f way = RR_vec3Sub(thing.position, bike.pos);
            const float ahead = RR_vec3Dot(way, bike.axes.x);
            if (isTrafficLight(thing) && ahead > 12 && ahead < 40 && RR_vec3Length(way) < 45 && std::popcount(signals.rulesOf(number).lit(signals.on)) >= 1) {
                savePicture(ride.look(1280, 720), std::format("{}/signals_{}.ppm", folder, pictures++));
                ride.go(1.5);
                break;
            }
            number++;
        }
    }
    expect(pictures > 0, "there are traffic lights on the way");
}

// The puddle of the head lamp where the steepest roads begin to go up.
void testHills(Drawing& drawing, const std::string& folder) {
    constexpr std::size_t FIRST = 12;  // curves
    std::string track_id;
    float steepest = 0;
    for (const auto& [id, track] : raceContent(drawing.assets).tracks) {
        const TrackPath& path = *track.path;
        for (std::size_t i = 0; i + 1 < std::min(path.road_levels.size(), FIRST) && i * 2 + 2 < path.nodes.size(); i++) {
            const auto &from = path.nodes[i * 2].pos, &to = path.nodes[i * 2 + 2].pos;
            const float rise = (path.road_levels[i + 1].height - path.road_levels[i].height) / std::max(std::hypot(to.x - from.x, to.y - from.y), 20.0f);
            if (rise > steepest) {
                steepest = rise;
                track_id = id.text();
            }
        }
    }
    std::printf("      %s goes up by %.2f\n", track_id.c_str(), steepest);
    RaceChoices choices = choose(track_id.c_str(), 1);
    choices.computer_riders.count = 1;
    choices.sun_height = -24;
    Hands ride(drawing, choices, folder);
    ride.settings.aspect_ratio = 1;
    ride.settings.has_sunlight = ride.settings.has_shadows = true;
    ride.race.hands = [&](const Rider& rider, std::size_t) { return roadInput(ride.world(), rider, 0); };
    ride.waitForStart();
    drawing.renderer->setSettings(renderSettings(ride.settings));
    ride.tap(LIGHTS_KEY);
    // The bike follows the road: it turns up most where the road does.
    float before = 0, most = 0.02f, highest = 0;
    for (int i = 0; i < 250; i++) {
        ride.go(0.16);
        const Axes& axes = ride.rider().machine.body.axes;
        const float rise = axes.x.z;
        if (axes.z.z > 0.8f && rise - before > most) {
            most = rise - before;
            savePicture(ride.look(1280, 720), folder + "/hill_begins.ppm");
        }
        if (axes.z.z > 0.8f && rise > highest + 0.04f) {
            highest = rise;
            savePicture(ride.look(1280, 720), folder + "/hill_up.ppm");
        }
        before = rise;
    }
    std::printf("      the bike went up by %.2f, and turned up by %.2f\n", highest, most);
}

// The new clouds: more of them with the weather's amount, and switched on and off during a race.
void testNewClouds(Drawing& drawing, const std::string& folder) {
    // Only the sky, seen from below.
    Settings settings = Hands::startSettings();
    settings.aspect_ratio = ASPECT_WINDOW;
    const ImageId image = drawing.renderer->addImage(1280, 720);
    const auto skyOf = [&](const std::string& name, const Weather& weather, float sun_height = 45, float rise = 0.35f, float heading = 0.6f, float seconds = 0) {
        const Sky sky = {weather, sun_height};
        WeatherShow show;
        show.begin(sky);
        show.update(sky, 0, seconds);
        Scene around;
        around.background.panorama = drawing.sky;
        around.sunlight = sunlightAt(sun_height);
        show.addTo(around);
        View view;
        view.scene = &around;
        view.camera.forward = {std::cos(heading), std::sin(heading), rise};
        const Frame frame = {{}, image, {view}, nullptr};
        drawing.renderer->draw({&frame, 1});
        Picture picture = drawing.renderer->readImage(image);
        savePicture(picture, std::format("{}/sky_{}.ppm", folder, name));
        return picture;
    };
    const auto blueOf = [](const Picture& picture) {
        double blue = 0;
        for (std::size_t i = 0; i < picture.pixels.size(); i += 4) {
            blue += picture.pixels[i + 2] - picture.pixels[i];
        }
        return blue / static_cast<double>(picture.pixels.size() / 4);
    };
    drawing.renderer->setSettings(renderSettings(settings));
    for (const bool is_new : {false, true}) {
        settings.has_new_clouds = is_new;
        updateSky(drawing, settings);
        expect(drawing.sky.clouds.size() == (is_new ? 5 : 0), is_new ? "the new clouds have all their pictures" : "the original's sky to begin with");
        const std::string style = is_new ? "new" : "original";
        double before = 255;
        for (int percent = 0; percent <= 100; percent += 25) {
            const double blue = blueOf(skyOf(std::format("{}_{}", style, percent), {.clouds = static_cast<float>(percent) / 100}));
            expect(blue < before || (blue < 25 && before < 25), std::format("{} % clouds: the sky is {:.0f} blue", percent, blue).c_str());
            before = blue;
        }
        expect(before < 40, "a closed sky is grey");
        skyOf(style + "_evening", {.clouds = 0.25f}, 3);
        skyOf(style + "_night", {.clouds = 0.25f}, -24);
        skyOf(style + "_up", {.clouds = 0.5f}, 45, 3);
    }
    for (const bool is_new : {false, true}) {
        settings.has_new_clouds = is_new;
        // How far two pictures are from each other, at what is the same direction in the world.
        const auto slides = [&](bool turns, float heading, float other_heading, float other_wind) {
            settings.sky_turns = turns;
            updateSky(drawing, settings);
            const auto look = [&](float to, float wind) {
                return skyOf(std::format("{}_{}_{:.1f}_{}", is_new ? "new" : "original", turns ? "turns" : "stays", to, wind), {.clouds = 0.5f, .wind = wind}, 45, 0.2f, to, wind * 60);
            };
            const Picture first = look(heading, 0), second = look(other_heading, other_wind);
            const Camera camera;
            const float zoom_y = 1 / std::tan(camera.view_angle * PI / 360), zoom_x = zoom_y * 720 / (1280 * camera.stretch);
            const auto axes = [](float to) {
                const Vec3f ahead = RR_vec3Scale({std::cos(to), std::sin(to), 0.2f}, 1 / std::sqrt(1.04f));
                const Vec3f right = {std::sin(to), -std::cos(to), 0};
                return std::array{ahead, right, RR_vec3Cross(right, ahead)};
            };
            const auto from = axes(other_heading), into = axes(heading);
            double difference = 0;
            int count = 0;
            for (int y = 8; y < 720; y += 16) {
                for (int x = 8; x < 1280; x += 16) {
                    const float right = (static_cast<float>(x) / 640 - 1) / zoom_x, up = (1 - static_cast<float>(y) / 360) / zoom_y;
                    const Vec3f way = RR_vec3Add(from[0], RR_vec3Add(RR_vec3Scale(from[1], right), RR_vec3Scale(from[2], up)));
                    const float depth = RR_vec3Dot(way, into[0]);
                    const auto at_x = static_cast<int>((RR_vec3Dot(way, into[1]) / depth * zoom_x + 1) * 640);
                    const auto at_y = static_cast<int>((1 - RR_vec3Dot(way, into[2]) / depth * zoom_y) * 360);
                    if (depth > 0 && at_x >= 0 && at_y >= 0 && at_x < 1280 && at_y < 720) {
                        for (int color = 0; color < 3; color++) {
                            difference += std::abs(first.pixels[static_cast<std::size_t>((at_y * 1280 + at_x) * 4 + color)] - second.pixels[static_cast<std::size_t>((y * 1280 + x) * 4 + color)]);
                            count++;
                        }
                    }
                }
            }
            return difference / count;
        };
        const double stays = std::max(slides(false, 0.6f, 0.9f, 0), slides(false, 3.0f, 3.3f, 1)), moves = slides(true, 0.6f, 0.9f, 0);
        expect(stays < 3 && moves > stays * 3, std::format("clouds keep their places in the world when one turns, in any wind: {:.1f} of 255 off, the original's {:.1f}", stays, moves).c_str());
    }
    // From one amount to the next nothing may jump.
    double most = 0;
    std::vector<std::uint8_t> last;
    for (int step = 0; step <= 50; step++) {
        const Picture picture = skyOf("growing", {.clouds = static_cast<float>(step) / 50});
        double change = 0;
        for (std::size_t i = 0; i < last.size(); i++) {
            change += std::abs(picture.pixels[i] - last[i]);
        }
        most = std::max(most, last.empty() ? 0 : change / static_cast<double>(last.size()));
        last = picture.pixels;
    }
    expect(most < 12, std::format("they grow slowly: at most {:.1f} of 255 in a fiftieth", most).c_str());
    drawing.renderer->remove(image);

    RaceChoices choices = choose("base:track_milk_run", 1);
    choices.sun_height = 45;
    Hands ride(drawing, choices, folder);
    ride.settings.aspect_ratio = ASPECT_WINDOW;
    ride.race.hands = [&](const Rider& rider, std::size_t) { return roadInput(ride.world(), rider, 0); };
    ride.waitForStart();
    ride.go(9);
    const auto change = [&](bool is_new) {
        ride.tap(SDL_SCANCODE_F1);
        ride.settings.has_new_clouds = is_new;
        if (is_new) {
            ride.tap(SDL_SCANCODE_E);  // to the Graphics tab
            savePicture(ride.look(1280, 720), folder + "/clouds_settings.ppm");
        }
        ride.tap(SDL_SCANCODE_F1);
        ride.go(0.2);
    };
    change(false);
    expect(drawing.sky.clouds.empty(), "a race with the original's");
    savePicture(ride.look(1280, 720), folder + "/clouds_race_original.ppm");
    change(true);
    expect(drawing.sky.clouds.size() == 5, "switched during the race");
    savePicture(ride.look(1280, 720), folder + "/clouds_race_new.ppm");
    for (const auto& [name, weather] : {std::pair{"cloudy", Weather{.clouds = 0.5f, .wind = 0.25f}}, std::pair{"rain", Weather{.rain = 0.5f, .clouds = 0.75f, .darkness = 0.25f, .wind = 0.25f, .wet_road = 1}},
                                        std::pair{"storm", Weather{.rain = 1, .clouds = 1, .darkness = 0.75f, .wind = 0.75f, .wet_road = 1}}}) {
        const_cast<World&>(ride.world()).sky.weather = weather;
        ride.go(6);  // it comes slowly
        savePicture(ride.look(1280, 720), std::format("{}/clouds_race_{}.ppm", folder, name));
    }
    change(false);
    expect(drawing.sky.clouds.empty(), "and the original's are back");
}

// Each part of the weather in the same place, and a day that goes by.
void testWeather(Drawing& drawing, const std::string& folder) {
    struct Look {
        const char* name;
        Weather weather;
        float sun_height = 45;
    };
    const Look looks[] = {
        {"clear", {}},
        {"cloudy", {.clouds = 0.5f, .wind = 0.25f}},
        {"fog", {.fog = 0.75f, .clouds = 0.25f}},
        {"fog_clouds", {.fog = 0.25f, .fog_clouds = 1, .clouds = 0.25f}},
        {"fog_clouds_night", {.fog_clouds = 1}, -24},
        {"rain", {.rain = 0.5f, .clouds = 0.75f, .darkness = 0.25f, .wind = 0.25f, .wet_road = 1}},
        {"storm", {.rain = 1, .clouds = 1, .darkness = 0.75f, .wind = 0.75f, .lightning = 1, .wet_road = 1}},
        {"snow", {.snow = 0.5f, .clouds = 0.5f, .wind = 0.25f}},
        {"blizzard", {.snow = 1, .fog = 0.5f, .clouds = 1, .wind = 1}},
        {"night_rain", {.rain = 1, .clouds = 0.5f, .wet_road = 1}, -24},
        {"heat", {.heat = 1}},
    };
    RaceChoices choices = choose("base:track_milk_run", 1);
    choices.computer_riders.count = 8;
    choices.sun_height = 40;
    choices.day_minutes = 3;
    choices.weather->wind = 0.5f;
    Hands ride(drawing, choices, folder);
    ride.settings.aspect_ratio = 1;
    ride.race.hands = [&](const Rider& rider, std::size_t) { return roadInput(ride.world(), rider, 0); };
    ride.waitForStart();
    expect(ride.world().sky.weather == choices.weather, "the race begins with the chosen weather");
    ride.go(9);
    const Sky& sky = ride.world().sky;
    const float passed = static_cast<float>(ride.world().step) * ride.world().rules.stepSeconds();
    expect(std::abs(sky.sun_height - (40 - passed)) < 0.1f, std::format("the sun has gone down to {} degrees", sky.sun_height).c_str());

    const_cast<Sky&>(sky).day_minutes = 0;
    drawing.renderer->setSettings(renderSettings(ride.settings));
    const auto cloudsNow = [&] {
        std::vector<Vec3d> places;
        for (const Sprite& sprite : ride.screen.frame(0).views[0].only_here->sprites) {
            if (sprite.texture == drawing.uploaded.fog_cloud) {
                places.push_back(sprite.position);
            }
        }
        return places;
    };
    std::vector<std::uint8_t> clear;
    for (const Look& look : looks) {
        const_cast<Sky&>(sky).weather = look.weather;
        const_cast<Sky&>(sky).sun_height = look.sun_height;
        ride.go(6);  // it comes slowly
        // Until just after a lightning has begun.
        const auto hasFlash = [&] {
            const std::optional<Strike> strike = strikeAt(ride.world().step * static_cast<double>(ride.world().rules.stepSeconds()), look.weather.lightning);
            return strike && strike->age >= 0.05f && strike->age < 0.1f;  // the picture is up to a step behind
        };
        for (int i = 0; i < 300 && look.weather.lightning > 0 && !hasFlash(); i++) {
            ride.go(0.04);
        }
        const Picture picture = ride.look(1280, 720);
        savePicture(picture, std::format("{}/weather_{}.ppm", folder, look.name));
        for (const auto& pass : drawing.renderer->stats().passes) {
            std::printf("      %s: %s %.2f ms\n", look.name, pass.name.c_str(), pass.gpu_ms);
        }
        expect(picture.pixels != clear, std::format("{} looks different", look.name).c_str());
        clear = picture.pixels;
        if (&look == &looks[5]) {
            const auto shownSpeed = [&] {
                const auto& speed = ride.screen.frame(0).views[0].speed;
                return std::hypot(speed.x, speed.y);
            };
            const auto riding = shownSpeed();
            ride.tap(SDL_SCANCODE_ESCAPE);
            ride.go(1);
            expect(ride.screen.menu() != nullptr && riding > 5 && shownSpeed() == 0, "the rain stands upright in the pause");
            savePicture(ride.look(1280, 720), folder + "/weather_rain_paused.ppm");
            ride.tap(SDL_SCANCODE_ESCAPE);
            ride.go(1);
            expect(ride.screen.menu() == nullptr && shownSpeed() > 5, "and leans over again when one rides on");
        }
        if (&look == &looks[3]) {
            // One rides through the fog clouds: they stay where they are, however one turns.
            int stayed = 0, seen_again = 0;
            for (int i = 0; i < 6; i++) {
                const std::vector<Vec3d> before = cloudsNow();
                ride.go(0.3);
                const std::vector<Vec3d> now = cloudsNow();
                for (const Vec3d& place : now) {
                    // None is between two squares: so near an old one it is the same.
                    const auto nearest = [&](double most) { return std::ranges::any_of(before, [&](const Vec3d& old) { return std::hypot(old.x - place.x, old.y - place.y, old.z - place.z) <= most; }); };
                    stayed += nearest(0);
                    seen_again += nearest(0.5);
                }
                savePicture(ride.look(1280, 720), std::format("{}/weather_through_{}.ppm", folder, i));
            }
            // At night with lights on, close together: they are gone before the bike gets there.
            const_cast<Sky&>(sky).sun_height = -36;
            for (auto [id, rider] : const_cast<World&>(ride.world()).riders) {
                rider.has_lights = true;
            }
            for (int i = 0; i < 6; i++) {
                ride.go(0.15);
                const View seen = ride.screen.frame(0).views[0];
                const Rider& own = *ride.world().riders.find(ride.world().race.order[static_cast<std::size_t>(ride.world().race.leader)].rider);
                const Vec3f& bike = own.machine.body.pos;
                const float bike_ahead = static_cast<float>((bike.x - seen.camera.eye.x) * seen.camera.forward.x + (bike.y - seen.camera.eye.y) * seen.camera.forward.y);
                const bool is_free = std::ranges::none_of(seen.only_here->sprites, [&](const Sprite& sprite) {
                    const double before = (sprite.position.x - seen.camera.eye.x) * seen.camera.forward.x + (sprite.position.y - seen.camera.eye.y) * seen.camera.forward.y;
                    return sprite.texture == drawing.uploaded.fog_cloud && before < bike_ahead;
                });
                expect(is_free, "no fog cloud between the camera and the bike");
                savePicture(ride.look(1280, 720), std::format("{}/weather_puffs_{}.ppm", folder, i));
            }
            expect(stayed > 50 && stayed == seen_again, std::format("{} of {} fog clouds have stayed in their places", stayed, seen_again).c_str());
        }
    }

    // In turns the camera swings to the side, but the rain must not lean over with it.
    const_cast<Sky&>(sky).weather = looks[5].weather;
    const_cast<Sky&>(sky).sun_height = 45;
    float most_aside = 0, most_turn = 0, fastest = 0;
    for (int i = 0; i < 240; i++) {
        const float steer = i / 40 % 2 == 0 ? 80.0f : -80.0f;
        ride.race.hands = [&](const Rider& rider, std::size_t) {
            RiderInput input = roadInput(ride.world(), rider, 0);
            input.steer = static_cast<std::int8_t>(steer);
            return input;
        };
        const Vec3d before = ride.eye();
        ride.go(0);
        const View seen = ride.screen.frame(0).views[0];
        const Vec3f ahead = seen.camera.forward;
        const float length = std::hypot(ahead.x, ahead.y);
        const auto aside = [&](double x, double y) { return static_cast<float>(std::abs(x * ahead.y - y * ahead.x) / length); };
        most_aside = std::max(most_aside, aside(seen.speed.x, seen.speed.y));
        most_turn = std::max(most_turn, aside(seen.camera.eye.x - before.x, seen.camera.eye.y - before.y) * 60);
        fastest = std::max(fastest, std::hypot(seen.speed.x, seen.speed.y));
        if (i == 30 || i == 70) {
            savePicture(ride.look(1280, 720), std::format("{}/weather_turn_{}.ppm", folder, i));
        }
    }
    std::printf("      the camera went %.1f m/s to the side, the rain %.2f, and %.1f ahead\n", most_turn, most_aside, fastest);
    expect(most_turn > 1 && most_aside < 0.1f && fastest > 5, "in turns the rain doesn't lean to the side");

    // Towards the lightning.
    WeatherShow show;
    const Sky stormy = {looks[6].weather, 10};
    show.begin(stormy);
    double at = 0;
    while (!strikeAt(at, 1)) {
        at += 0.02;
    }
    show.update(stormy, at, 0);
    Scene around;
    around.background.panorama.strips = drawing.uploaded.sky;
    around.sunlight = sunlightAt(10);
    show.addTo(around);
    View view;
    view.scene = &around;
    view.camera.forward = {std::cos(around.weather.bolt_heading), std::sin(around.weather.bolt_heading), 0.2f};
    const ImageId image = drawing.renderer->addImage(1280, 720);
    const Frame frame = {{}, image, {view}, nullptr};
    drawing.renderer->draw({&frame, 1});
    savePicture(drawing.renderer->readImage(image), folder + "/weather_bolt.ppm");
    drawing.renderer->remove(image);
    expect(drawing.renderer->stats().validation_messages == 0, "Vulkan has nothing to say");
}

// Fights with one to four players: the HUD with weapons, power-ups and messages, and pickups before them.
void testFightPictures(Drawing& drawing, const std::string& folder) {
    for (const int players : {1, 2, 4}) {
        Hands ride(drawing, choose("base:track_bayside", players), folder);
        ride.race.stage = [&](World& world) {
            holdTogether(world);
            if (world.step % 25 == 0) {
                const Body& body = world.riders.find(ride.race.ownRiders()[0])->machine.body;
                world.race.pickups.push_back({static_cast<PickupKind>(world.step / 25 % PICKUP_KIND_COUNT), RR_vec3Add(body.pos, RR_vec3Scale(body.axes.x, 45))});
            }
        };
        ride.race.hands = [&](const Rider& rider, std::size_t player) {
            RiderInput input = roadInput(ride.world(), rider, static_cast<float>(player) * 1.2f);
            const std::uint32_t time = ride.world().step + static_cast<std::uint32_t>(player) * 7;
            constexpr RideButton BLOWS[] = {RideButton::PUNCH, RideButton::BACKHAND, RideButton::KICK};
            input.buttons.set(BLOWS[time / 25 % 3], time % 25 < 14);
            return input;
        };
        ride.waitForStart();
        for (int i = 0; i < 12; i++) {
            ride.go(2);
            for (const HudStyle style : {HudStyle::N64, HudStyle::PLAIN}) {
                ride.settings.hud = static_cast<int>(style);
                ride.go(0);
                savePicture(ride.look(1280, 720), std::format("{}/fight_{}_{}_{}.ppm", folder, style == HudStyle::N64 ? "n64" : "plain", players, i));
            }
            ride.settings.hud = static_cast<int>(HudStyle::N64);
        }
    }
}

// Lots of vehicles that come and go along, seen by one and by four, and a crash into one of them.
void testTraffic(Drawing& drawing, const std::string& folder) {
    for (const int players : {1, 4}) {
        RaceChoices choices = choose("base:track_milk_run", players);
        choices.vehicles_per_km = 9;
        Hands ride(drawing, choices, folder);
        ride.race.hands = [&](const Rider& rider, std::size_t player) { return roadInput(ride.world(), rider, static_cast<float>(player) * 2.5f - 3); };
        ride.waitForStart();
        std::set<int> with_us;
        std::set<int> against_us;
        int crashes = 0;
        for (int i = 0; i < 24; i++) {
            ride.go(2);
            savePicture(ride.look(1280, 720), std::format("{}/traffic_{}_{}.ppm", folder, players, i));
            for (const auto [id, vehicle] : ride.world().vehicles) {
                (vehicle.dir > 0 ? with_us : against_us).insert(vehicle.number);
            }
            crashes += ride.rider().machine.tumbling ? 1 : 0;
        }
        std::printf("      %d players: %zu vehicles along with them, %zu against them, crashed in %d of 24 pictures\n", players, with_us.size(), against_us.size(), crashes);
        expect(with_us.size() > 3 && against_us.size() > 3, "vehicles in both directions");
    }

    // One stands across the road's right half, a little way ahead.
    Hands ride(drawing, choose("base:track_milk_run"), folder);
    bool is_placed = false;
    ride.race.stage = [&](World& world) {
        const Rider& rider = *world.riders.find(ride.race.ownRiders()[0]);
        const TrackPath& path = *world.content.tracks.find(world.track)->path;
        if (world.race.phase == RacePhase::RACING && !is_placed && rider.machine.body.speed > 25) {
            is_placed = true;
            for (int i = 0; i < 6; i++) {
                addVehicle(world, path, i * 7, trackPosOf(world, rider).dist + 60 + static_cast<float>(i) * 14, i % 2 == 0 ? 1.0f : -1.0f);
            }
        }
        for (auto [id, vehicle] : world.vehicles) {
            vehicle.body.vel = RR_vec3Scale(vehicle.body.vel, 0.5f);
        }
    };
    ride.race.hands = [&](const Rider& rider, std::size_t) {
        float offset = 4;
        for (const VehicleId id : ride.world().race.traffic) {
            const Vehicle& vehicle = *ride.world().vehicles.find(id);
            offset = vehicle.dir > 0 && vehicle.dist > trackPosOf(ride.world(), rider).dist ? vehicle.offset : offset;
        }
        return roadInput(ride.world(), rider, offset);
    };
    ride.waitForStart();
    int touched = 0;
    for (int i = 0; i < 1200 && !is_placed; i++) {
        ride.go(0);
    }
    for (int i = 0; i < 40; i++) {
        ride.go(0.15);
        touched += ride.rider().machine.tumbling || ride.rider().machine.body.speed < 15 ? 1 : 0;
        savePicture(ride.look(1280, 720), std::format("{}/car_crash_{}.ppm", folder, i));
    }
    expect(is_placed && touched > 0, "a bike that runs into a vehicle is stopped by it");
}

// The middle of a picture, for what is far away.
Picture middleOf(const Picture& picture, int width, int height, int up = 0) {
    Picture part = {width, height, {}};
    const int left = (picture.width - width) / 2;
    const int top = std::clamp((picture.height - height) / 2 - up, 0, picture.height - height);
    for (int y = 0; y < height; y++) {
        const auto row = picture.pixels.begin() + 4 * (static_cast<std::ptrdiff_t>(top + y) * picture.width + left);
        part.pixels.insert(part.pixels.end(), row, row + 4 * width);
    }
    return part;
}

// A place that far ahead of a bike and to its left.
Vec3f aheadOf(const Body& body, float ahead, float left) {
    const float heading = body.euler.z;
    return {body.pos.x + std::cos(heading) * ahead - std::sin(heading) * left, body.pos.y + std::sin(heading) * ahead + std::cos(heading) * left, body.pos.z};
}

int fallenPeople(const World& world) {
    int count = 0;
    for (const auto [id, person] : world.people) {
        count += person.isUpright() ? 0 : 1;
    }
    return count;
}

// People who stand and walk, near and far, then struck and run over, and lying there; and a whole ped hunt with its results.
void testPeoplePictures(Drawing& drawing, const std::string& folder) {
    {  // A bike that waits. Everybody whom there is walks about before it, and one for each distance beyond.
        Hands ride(drawing, choose("base:track_milk_run"), folder);
        bool are_placed = false;
        ride.race.stage = [&](World& world) {
            if (are_placed || world.step < 60) {
                return;
            }
            are_placed = true;
            const Body& body = world.riders.find(ride.race.ownRiders()[0])->machine.body;
            for (int i = 0; i < PERSON_SKIN_COUNT; i++) {
                addPerson(world, aheadOf(body, 8 + static_cast<float>(i / 7) * 3, static_cast<float>(i % 7) * 1.3f - 4), body.euler.z + static_cast<float>(i), FIRST_PERSON_SKIN + i);
            }
            for (int i = 0; i < 6; i++) {
                addPerson(world, aheadOf(body, 25 * std::pow(1.6f, static_cast<float>(i)), static_cast<float>(i % 2) * 3 - 1.5f), body.euler.z, FIRST_PERSON_SKIN + i);
            }
            for (int i = 0; i < POLICE_OUTFIT_COUNT; i++) {
                addPerson(world, aheadOf(body, 6, static_cast<float>(i) * 1.3f - 2.6f), body.euler.z + PI, FIRST_POLICE_OUTFIT + i);
            }
        };
        ride.race.hands = [](const Rider&, std::size_t) { return RiderInput{.buttons = {RideButton::BRAKE}}; };
        for (int i = 0; i < 1200 && !are_placed; i++) {
            ride.go(0);
        }
        ride.go(1);
        std::map<std::uint32_t, Vec3f> places;
        for (const auto [id, person] : ride.world().people) {
            places[id.index] = person.body.pos;
        }
        for (int i = 0; i < 12; i++) {
            const Picture picture = ride.look(3840, 2160);
            savePicture(middleOf(picture, 1920, 1080), std::format("{}/people_near_{}.ppm", folder, i));
            savePicture(middleOf(picture, 640, 360, 520), std::format("{}/people_far_{}.ppm", folder, i));
            ride.go(i < 6 ? 0.1 : 2);
        }
        int walked = 0;
        for (const auto [id, person] : ride.world().people) {
            walked += std::hypot(places[id.index].x - person.body.pos.x, places[id.index].y - person.body.pos.y) > 1 ? 1 : 0;
        }
        std::printf("      %zu people before a bike that waits, %d of them walked\n", ride.world().people.size(), walked);
        expect(ride.world().people.size() > 25 && walked > 10, "people walk about");
        // Vehicles from both sides, until many lie there.
        ride.race.stage = [&](World& world) {
            const Rider& rider = *world.riders.find(ride.race.ownRiders()[0]);
            if (world.race.phase == RacePhase::RACING && world.step % 50 == 0 && world.vehicles.size() < 8) {
                const bool is_coming = world.step % 100 == 0;
                addVehicle(world, *world.content.tracks.find(world.track)->path, static_cast<int>(world.step / 50 % 44), trackPosOf(world, rider).dist + (is_coming ? 70 : 3), is_coming ? -1.0f : 1.0f);
            }
        };
        ride.waitForStart();
        for (int i = 0; i < 24; i++) {
            ride.go(0.5);
            savePicture(ride.look(1280, 720), std::format("{}/people_run_over_{}.ppm", folder, i));
        }
        const int fallen = fallenPeople(ride.world());
        std::printf("      vehicles ran over %d of them\n", fallen);
        expect(fallen > 2, "vehicles run them over, and they stay lying");
    }
    {  // Through them, hitting whoever is beside the bike.
        Hands ride(drawing, choose("base:track_milk_run"), folder);
        std::uint32_t last_step = 0;
        ride.race.stage = [&](World& world) {
            Rider& rider = *world.riders.find(ride.race.ownRiders()[0]);
            rider.machine.health = rider.machine.max_health;  // crashes for ever
            if (world.race.phase == RacePhase::RACING && world.step >= last_step + 40 && rider.machine.body.speed > 12 && !rider.machine.tumbling) {
                last_step = world.step;
                for (int i = 0; i < 4; i++) {
                    addPerson(world, aheadOf(rider.machine.body, 45 + static_cast<float>(i) * 5, i == 0 ? 0 : i % 2 == 0 ? 1.4f : -1.4f), rider.machine.body.euler.z + 2, FIRST_PERSON_SKIN + static_cast<int>(world.step / 40 + static_cast<std::uint32_t>(i) * 5) % PERSON_SKIN_COUNT);
                }
            }
        };
        ride.race.hands = [&](const Rider& rider, std::size_t) {
            RiderInput input = roadInput(ride.world(), rider, 1);
            input.throttle = rider.machine.body.speed > 22 ? std::uint8_t{0} : input.throttle;
            input.buttons.set(ride.world().step % 40 < 20 ? RideButton::PUNCH : RideButton::KICK, ride.world().step % 20 < 12);
            return input;
        };
        ride.waitForStart();
        int pictures = 0;
        for (int i = 0; i < 60 * 150 && pictures < 40; i++) {
            const int before = fallenPeople(ride.world());
            ride.go(0);
            if (fallenPeople(ride.world()) > before) {
                for (int j = 0; j < 4; j++) {
                    savePicture(ride.look(1280, 720), std::format("{}/people_hit_{}.ppm", folder, pictures++));
                    ride.go(0.12);
                }
            }
        }
        std::printf("      %d people hit by riders, in %d pictures\n", ride.rider().people_hit, pictures);
        expect(pictures >= 20 && ride.rider().people_hit > 4, "people are struck and run over");
    }
    for (const int players : {1, 3}) {
        RaceChoices choices = choose("base:track_milk_run", players, GameMode::PED_HUNT);
        choices.people_per_km.reset();
        choices.vehicles_per_km.reset();
        choices.computer_riders.count = 4;
        Hands ride(drawing, choices, folder, 30);
        ride.race.hands = [&](const Rider& rider, std::size_t player) {
            const World& world = ride.world();
            float offset = static_cast<float>(player) * 2.5f;
            float nearest = 60;
            for (const auto [id, person] : world.people) {  // at whoever is next
                const Vec3f to = RR_vec3Sub(person.body.pos, rider.machine.body.pos);
                const float ahead = RR_vec3Dot(to, rider.machine.body.axes.x);
                if (person.isUpright() && ahead > 5 && ahead < nearest) {
                    nearest = ahead;
                    offset = rider.path.road_offset - RR_vec3Dot(to, rider.machine.body.axes.y);
                }
            }
            return roadInput(world, rider, offset);
        };
        ride.waitForStart();
        savePicture(ride.look(1280, 720), std::format("{}/ped_hunt_{}_start.ppm", folder, players));
        int pictures = 0;
        int seen = 0;
        for (int i = 0; i < 30 * 300 && !ride.screen.isRaceOver(); i++) {
            ride.go(0);
            const int score = static_cast<int>(ride.rider().score);
            if (score > seen && pictures < 8) {
                seen = score;
                savePicture(ride.look(1280, 720), std::format("{}/ped_hunt_{}_{}.ppm", folder, players, pictures++));
            }
        }
        std::printf("      %d players: %u points for the first\n", players, ride.rider().score);
        expect(seen > 0 && ride.screen.isRaceOver(), "a ped hunt gives points and gets to its results");
        ride.go(1.5);
        ride.picture(std::format("ped_hunt_results_{}", players));
    }
    {  // Far more than ever come by themselves, with 64 riders and four views.
        constexpr int CROWD = 1000;
        RaceChoices choices = choose("base:track_milk_run", 4);
        choices.computer_riders.count = 60;
        choices.vehicles_per_km = 9;
        choices.people_per_km = 1000;
        Hands ride(drawing, choices, folder);
        bool are_placed = false;
        ride.race.stage = [&](World& world) {
            if (!are_placed && world.step >= 60) {
                are_placed = true;
                const Body& body = world.riders.find(ride.race.ownRiders()[0])->machine.body;
                for (int i = 0; i < CROWD; i++) {
                    addPerson(world, aheadOf(body, 40 + static_cast<float>(i / 8) * 2, static_cast<float>(i % 8) * 1.8f - 6), static_cast<float>(i), FIRST_PERSON_SKIN + i % PERSON_SKIN_COUNT);
                }
            }
        };
        ride.race.hands = [&](const Rider& rider, std::size_t player) { return roadInput(ride.world(), rider, static_cast<float>(player) * 2 - 3); };
        ride.waitForStart();
        const Uint64 before = SDL_GetTicksNS();
        for (int i = 0; i < 8; i++) {
            ride.go(1);
            savePicture(ride.look(1920, 1080), std::format("{}/people_crowd_{}.ppm", folder, i));
        }
        const double seconds = static_cast<double>(SDL_GetTicksNS() - before) / 1e9;
        std::printf("      %zu people and %zu riders, %d of them run over; 8 s in four views took %.1f s\n", ride.world().people.size(), ride.world().riders.size(), fallenPeople(ride.world()), seconds);
        expect(ride.world().people.size() > CROWD / 2 && fallenPeople(ride.world()) > 20, "a crowd of a thousand is there and drawn");
    }
}

int policeOut(const World& world) {
    int count = 0;
    for (const auto [id, rider] : world.riders) {
        count += rider.info.is_cop && rider.is_active && rider.control == RiderControl::COMPUTER ? 1 : 0;
    }
    return count;
}

// At whoever is next, striking; else along the road.
RiderInput chasingInput(const World& world, const Rider& rider) {
    const Rider* const other = world.riders.find(rider.body.nearest);
    const bool is_close = other != nullptr && rider.body.nearest_distance < 80;
    RiderInput input = roadInput(world, rider, is_close ? other->path.road_offset + 0.8f : 1);
    input.buttons.set(RideButton::PUNCH, rider.body.nearest_distance < 3 && world.step % 12 < 2);
    return input;
}

// What was asked for of the ROM's sounds, while it exists.
class SoundWatch {
public:
    explicit SoundWatch(GameSound& sound) : m_sound(sound) {
        m_sound.on_play = [this](SoundNumber number, const PlayOptions& options) { played.push_back({number, options}); };
    }
    ~SoundWatch() { m_sound.on_play = nullptr; }
    SoundWatch(const SoundWatch&) = delete;
    SoundWatch& operator=(const SoundWatch&) = delete;

    int count(SoundNumber number) const { return static_cast<int>(std::ranges::count(played, number, &Played::number)); }
    // Of the players themselves: from the middle.
    int countOwn(SoundNumber number) const { return static_cast<int>(std::ranges::count_if(played, [&](const Played& one) { return one.number == number && !one.options.place; })); }
    int count(std::initializer_list<SoundList> lists) const {
        return static_cast<int>(std::ranges::count_if(played, [&](const Played& one) {
            return std::ranges::any_of(lists, [&](SoundList list) { return std::ranges::find(soundsOf(list), one.number) != soundsOf(list).end(); });
        }));
    }
    int different() const {
        std::set<SoundNumber> all;
        std::ranges::transform(played, std::inserter(all, all.end()), &Played::number);
        return static_cast<int>(all.size());
    }

    struct Played {
        SoundNumber number;
        PlayOptions options;
    };
    std::vector<Played> played;

private:
    GameSound& m_sound;
};

// They wait at the roadside, chase, bust the player and stand in no result; then a race with players as the police.
void testPolicePictures(Drawing& drawing, const std::string& folder) {
    std::vector<RideEvent> events;
    const auto call = [&](World& world, float dist) {
        Ride ride(world, drawing.assets.world, makeStepLength(world.rules.stepSeconds()), events);
        return addPolice(ride, dist);
    };
    {  // One waits ahead and then chases.
        SoundWatch watch(silentSound());
        Hands ride(drawing, choose("base:track_milk_run"), folder);
        RiderId cop;
        ride.race.stage = [&](World& world) {
            const Rider& rider = *world.riders.find(ride.race.ownRiders()[0]);
            if (!cop && world.race.phase == RacePhase::RACING && rider.machine.body.speed > 12) {
                cop = call(world, trackPosOf(world, rider).dist + 60);
            }
        };
        ride.race.hands = [&](const Rider& rider, std::size_t) {
            RiderInput input = roadInput(ride.world(), rider, 1);
            input.throttle = rider.machine.body.speed > 30 ? std::uint8_t{0} : input.throttle;
            return input;
        };
        for (int i = 0; i < 1200 && !cop; i++) {
            ride.go(0);
        }
        const auto waits = [&] { return ride.world().riders.find(cop)->controls_filter == ControlsFilter::WAIT_FOR_LEADER; };
        expect(cop && waits(), "one waits at the roadside");
        int while_waiting = 0;
        for (int i = 0; i < 16; i++) {
            while_waiting += waits() ? 1 : 0;
            savePicture(ride.look(1280, 720), std::format("{}/police_roadside_{}.ppm", folder, i));
            ride.go(0.3);
        }
        bool came_close = false;
        for (int i = 0; i < 24; i++) {
            const Vec3f& own = ride.rider().machine.body.pos;
            came_close = came_close || RR_vec3Distance(own, ride.world().riders.find(cop)->machine.body.pos) < 12;
            savePicture(ride.look(1280, 720), std::format("{}/police_chase_{}.ppm", folder, i));
            ride.go(0.5);
        }
        expect(while_waiting > 3 && !waits() && came_close, "until the player has passed, and then they chase");
        expect(watch.count(SOUND_POLICE_BIKE_SIREN) > 0, "with the siren on");
    }
    // Both kinds of the HUD. The police catch him in about every second race, so there are several tries. False: he got away.
    const auto is_busted = [&](int style, std::uint32_t seed) {
        const std::string name = style == 0 ? "busted" : "busted_plain";
        RaceChoices choices = choose("base:track_milk_run");
        choices.computer_riders.count = 1;
        choices.police = PoliceChoice{3, 1};
        SoundWatch watch(silentSound());
        Hands ride(drawing, choices, folder, 30, {}, {}, nullptr, {}, seed);
        ride.settings.hud = style;
        float last_call = 0;
        ride.race.stage = [&](World& world) {
            Rider& rider = *world.riders.find(ride.race.ownRiders()[0]);
            rider.machine.health = rider.machine.max_health;
            rider.body.health = std::min(rider.body.health, 1.0f);
            for (auto [id, other] : world.riders) {
                if (other.control == RiderControl::COMPUTER && !other.info.is_cop) {
                    other.controls_filter = ControlsFilter::NO_CONTROLS;  // stays behind: the police are after the first one
                }
            }
            if (world.race.phase == RacePhase::RACING && world.race.time > last_call + 3 && !rider.info.busted) {
                last_call = world.race.time;
                call(world, trackPosOf(world, rider).dist - 20);
            }
        };
        ride.race.hands = [&](const Rider& rider, std::size_t) {
            RiderInput input = roadInput(ride.world(), rider, 1);
            input.throttle = rider.machine.body.speed > 45 ? std::uint8_t{0} : input.throttle;
            return input;
        };
        for (int i = 0; i < 30 * 200 && !ride.rider().info.busted && !ride.screen.isRaceOver(); i++) {
            ride.go(0);
        }
        if (!ride.rider().info.busted) {
            return false;
        }
        for (int i = 0; i < 18; i++) {
            savePicture(ride.look(1280, 720), std::format("{}/{}_{}.ppm", folder, name, i));
            ride.go(0.33);
        }
        expect(ride.world().race.phase == RacePhase::RACING, "once the player is busted the others ride on");
        expect(watch.count({SoundList::BUSTED_MALE, SoundList::BUSTED_FEMALE}) == 0, "and the policeman only speaks on the page after the race");
        return true;
    };
    for (const int style : {0, 1}) {
        constexpr std::uint32_t FIRST_SEED = 3, TRIES = 10;
        bool was_busted = false;
        for (std::uint32_t seed = FIRST_SEED; seed < FIRST_SEED + TRIES && !was_busted; seed++) {
            was_busted = is_busted(style, seed);
        }
        expect(was_busted, "the player is busted");
    }
    for (const int players : {1, 4}) {  // Cop mode, to its results.
        RaceChoices choices = choose("base:track_milk_run", players, GameMode::COP);
        choices.computer_riders.count = 6;
        choices.police = PoliceChoice{1, 0.2f};
        Hands ride(drawing, choices, folder, 30);
        ride.race.stage = [&](World& world) {
            for (auto [id, rider] : world.riders) {
                if (rider.info.is_cop) {
                    rider.machine.health = rider.machine.max_health;
                } else {
                    rider.body.health = std::min(rider.body.health, 4.0f);
                }
            }
        };
        ride.race.hands = [&](const Rider& rider, std::size_t) { return chasingInput(ride.world(), rider); };
        ride.go(1);
        savePicture(ride.look(1280, 720), std::format("{}/cop_mode_{}_start.ppm", folder, players));
        ride.waitForStart();
        const auto score = [&] {
            int sum = 0;
            for (std::size_t i = 0; i < static_cast<std::size_t>(players); i++) {
                sum += static_cast<int>(ride.rider(i).score);
            }
            return sum;
        };
        int pictures = 0, seen = 0;
        for (int i = 0; i < 30 * 300 && !ride.screen.isRaceOver(); i++) {
            ride.go(0);
            if (score() > seen && pictures < 24) {
                seen = score();
                for (int j = 0; j < 4; j++) {
                    savePicture(ride.look(1280, 720), std::format("{}/cop_mode_{}_{}.ppm", folder, players, pictures++));
                    ride.go(0.25);
                }
            }
        }
        std::printf("      %d players as the police: %d busted\n", players, score());
        expect(score() > 0 && ride.screen.isRaceOver(), "Cop mode gives points and gets to its results");
        ride.go(1.5);
        ride.picture(std::format("cop_mode_results_{}", players));
    }
    {  // Four players and the police, one of the four busted.
        RaceChoices choices = choose("base:track_milk_run", 4);
        choices.computer_riders.count = 4;
        choices.police = PoliceChoice{3, 1};
        Hands ride(drawing, choices, folder, 30);
        bool is_busted = false;
        ride.race.stage = [&](World& world) {
            if (world.race.time < 14 || is_busted) {
                return;
            }
            const RiderId cop = call(world, trackPosOf(world, *world.riders.find(ride.race.ownRiders()[1])).dist - 12);
            if (cop) {
                is_busted = true;
                Ride now(world, drawing.assets.world, makeStepLength(world.rules.stepSeconds()), events);
                Rider& victim = *world.riders.find(ride.race.ownRiders()[1]);
                bustRider(now, victim, *world.riders.find(cop));
                RR_bikeCrash(now, victim.machine);
            }
        };
        ride.race.hands = [&](const Rider& rider, std::size_t player) { return roadInput(ride.world(), rider, static_cast<float>(player) * 2 - 3); };
        ride.waitForStart();
        ride.go(16);
        for (int i = 0; i < 8; i++) {
            savePicture(ride.look(1280, 720), std::format("{}/police_split_{}.ppm", folder, i));
            ride.go(1);
        }
        expect(is_busted && ride.world().race.phase == RacePhase::RACING && policeOut(ride.world()) > 0, "with one of four players busted the others ride on");
    }
}

// All splits in windows of all shapes, in both styles, changed in the middle of the race.
void testHudShapes(Drawing& drawing, const std::string& folder) {
    constexpr Size SHAPES[] = {{1024, 768}, {1280, 720}, {2560, 1080}, {3840, 1080}};
    for (const int players : {1, 2, 3, 4}) {
        Hands ride(drawing, choose("base:track_bayside", players), folder);
        ride.settings.aspect_ratio = 1;
        drawing.renderer->setSettings(renderSettings(ride.settings));
        ride.race.hands = [&](const Rider& rider, std::size_t player) { return roadInput(ride.world(), rider, static_cast<float>(player) * 3); };
        ride.waitForStart();
        ride.go(10);
        for (const HudStyle style : {HudStyle::N64, HudStyle::PLAIN}) {
            ride.settings.hud = static_cast<int>(style);
            ride.go(0);
            for (const Size& size : SHAPES) {
                savePicture(ride.look(size.width, size.height), std::format("{}/shape_{}_{}_{}x{}.ppm", folder, style == HudStyle::N64 ? "n64" : "plain", players, size.width, size.height));
            }
        }
        ride.settings.aspect_ratio = 0;
        drawing.renderer->setSettings(renderSettings(ride.settings));
    }
}

// Whole races, now and then without anybody steering: falls, water, junctions, laps, the finish. The scripts must not fail once.
// Keeps the first picture of each message, warning and sign.
void testHudRaces(Drawing& drawing, const std::string& folder) {
    struct Race {
        const char* track;
        int players;
        GameMode mode;
    };
    constexpr Race RACES[] = {
        {"base:track_milk_run", 1, GameMode::THRASH}, {"base:track_bayside", 2, GameMode::THRASH}, {"base:track_that_dam_race", 1, GameMode::THRASH},
        {"base:track_pit_of_despair", 1, GameMode::THREE_LAPS}, {"base:track_figure_eight", 4, GameMode::THREE_LAPS}};
    std::map<std::string, int> seen;
    for (const Race& race : RACES) {
        Hands ride(drawing, choose(race.track, race.players, race.mode), folder, 30);
        ride.race.hands = [&](const Rider& rider, std::size_t player) {
            RiderInput input = roadInput(ride.world(), rider, static_cast<float>(player) * 3);
            if ((ride.world().step / 25 + player * 7) % 45 >= 40) {
                input.steer = player % 2 == 0 ? 70 : -70;
            }
            return input;
        };
        const Uint64 start = SDL_GetTicks();
        int pictures = 0;
        for (; pictures < 30 * 60 * 8 && !ride.screen.isRaceOver(); pictures++) {
            ride.go(0);
            for (std::size_t i = 0; i < ride.race.ownRiders().size(); i++) {
                UiView view;
                view.players = race.players;
                view.pixel = race.players > 1 ? 2.0f : 1.0f;
                view.row = race.players > 2 ? static_cast<int>(i) / 2 : static_cast<int>(i);
                view.column = race.players > 2 ? static_cast<int>(i) % 2 : 0;
                view.seconds = ride.world().race.clock;
                view.rider = ride.race.ownRiders()[i];
                for (const auto& drawn : ride.ui.scripts().drawHud(view, false)) {
                    std::string what;
                    if (const auto* const text = std::get_if<DrawnText>(&drawn)) {
                        what = text->text;
                    } else if (const auto* const picture = std::get_if<DrawnPicture>(&drawn)) {
                        what = picture->picture.text();
                    }
                    std::erase_if(what, [](char letter) { return letter >= '0' && letter <= '9'; });
                    bool is_name = false;
                    for (const auto [other_id, other] : ride.world().riders) {
                        is_name = is_name || what == other.name;
                    }
                    if (what.size() > 3 && !is_name && seen[what]++ == 3) {
                        std::string file = what;
                        std::ranges::replace_if(file, [](char letter) { return !SDL_isalnum(letter); }, '_');
                        savePicture(ride.look(1280, 720), std::format("{}/seen_{}.ppm", folder, file));
                    }
                }
            }
        }
        std::printf("      %s with %d: %.0f s of race in %.0f s, %s\n", race.track, race.players, pictures / 30.0, static_cast<double>(SDL_GetTicks() - start) / 1000,
                    ride.screen.isRaceOver() ? "to the results" : "not over yet");
        for (const RiderId id : ride.race.ownRiders()) {
            const RacerInfo& info = ride.world().riders.find(id)->info;
            std::printf("        lap %d, finished %d, wrecked %d\n", info.lap + 1, info.finished, info.wrecked);
        }
    }
    for (const auto& [what, count] : seen) {
        std::printf("      seen in %d pictures: %s\n", count, what.c_str());
    }
}

// Scripts hear of everything once, though steps are done again when the player does something else.
void testEventsOnce(Drawing& drawing, const std::string& folder) {
    const fs::path mods = modsWith(folder, "counter", "local count = 0\n"
                                                      "events.onRide(function(event) assert(event.kind and event.rider.name()) count = count + 1 end)\n"
                                                      "hud.add('counter:count', function() draw.text(count, 0, 0) end, { order = -1 })\n");
    RaceChoices choices = choose("base:track_milk_run");
    Settings settings = Hands::startSettings();
    ToldRace race(drawing.assets, choices, settings.bugs, 1);
    GameUi ui(settings, mods);
    RaceScreen screen(drawing, race, withLauncher(ui, settings), settings, folder + "/settings.txt", choices, nullptr, silentSound());
    const auto at = [](double seconds) { return SDL_NS_PER_SECOND + static_cast<Uint64>(seconds * 1e9); };
    screen.handleEvent(keyEvent(SDL_SCANCODE_W, true, at(0)));
    for (int picture = 0; picture < 60 * 30; picture++) {
        const double seconds = picture / 60.0;
        reportAlive();
        if (picture % 7 == 0) {  // left and right all the time, into whatever is there
            const bool is_left = picture % 14 == 0;
            screen.handleEvent(keyEvent(SDL_SCANCODE_A, is_left, at(seconds) - 1'000'000));
            screen.handleEvent(keyEvent(SDL_SCANCODE_D, !is_left, at(seconds) - 1'000'000));
        }
        screen.moveOn(at(seconds));
    }
    // Not the first step, which puts everybody on the grid, nor the last one, whose time isn't over.
    std::size_t wanted = 0;
    for (std::size_t i = 1; i + 1 < race.steps.size(); i++) {
        wanted += race.steps[i];
    }
    UiView view;
    view.rider = race.ownRiders()[0];
    const DrawList drawn = ui.scripts().drawHud(view, false);
    const std::string told = drawn.empty() ? "nothing" : std::get<DrawnText>(drawn[0]).text;
    std::printf("      %zu events, %d of %zu steps done again, a script was told of %s\n", wanted, race.redone, race.steps.size(), told.c_str());
    expect(race.redone > 100 && wanted > 100 && told == std::to_string(wanted), "a script hears of everything once");
}

// The same keys at the same moments, seen at different picture rates.
void testPictureRates(Drawing& drawing, const std::string& folder) {
    struct Press {
        double seconds;
        SDL_Scancode key;
        bool down;
    };
    constexpr Press PRESSES[] = {{5.5033, SDL_SCANCODE_W, true},   {8.1012, SDL_SCANCODE_D, true},  {8.1049, SDL_SCANCODE_D, false},
                                 {9.0071, SDL_SCANCODE_A, true},   {9.2222, SDL_SCANCODE_A, false}, {10.4, SDL_SCANCODE_S, true}};
    std::vector<Vec3f> ends;
    for (const double rate : {25.0, 30.0, 60.0, 144.0, 500.0}) {
        RaceChoices choices = choose("base:track_milk_run");
        Settings settings = Hands::startSettings();
        WatchedRace race(drawing.assets, choices, settings.bugs, 1);
        GameUi ui(settings);
        RaceScreen screen(drawing, race, ui, settings, folder + "/settings.txt", choices, nullptr, silentSound());
        constexpr Uint64 START = SDL_NS_PER_SECOND;
        std::size_t next = 0;
        for (int picture = 0; race.world().step <= WatchedRace::WATCHED_STEP;  /* until that one is over */ picture++) {
            const Uint64 now = START + static_cast<Uint64>(picture * 1e9 / rate);
            for (; next < std::size(PRESSES) && START + static_cast<Uint64>(PRESSES[next].seconds * 1e9) <= now; next++) {
                screen.handleEvent(keyEvent(PRESSES[next].key, PRESSES[next].down, START + static_cast<Uint64>(PRESSES[next].seconds * 1e9)));
            }
            reportAlive();
            screen.draw(now);
        }
        ends.push_back(race.place);
        std::printf("      %3.0f pictures a second: at %.6f %.6f %.6f\n", rate, race.place.x, race.place.y, race.place.z);
    }
    const auto is_same = [&](const Vec3f& end) { return end.x == ends[0].x && end.y == ends[0].y && end.z == ends[0].z; };
    expect(std::ranges::all_of(ends, is_same), "a race goes exactly the same way at every picture rate");
}

// Each step done once, at its end, as the physics alone would do it.
class OnceRace : public LocalRace {
public:
    using LocalRace::LocalRace;
    bool canRedo() const override { return false; }
};

// Remembers how each step ended the last time that it was done.
template <typename Base>
class RecordedRace : public Base {
public:
    using Base::Base;
    void step(std::span<const RiderInput> inputs, std::vector<RideEvent>& events) override {
        Base::step(inputs, events);
        record(events);
    }
    void redo(std::span<const RiderInput> inputs, std::vector<RideEvent>& events) override {
        Base::redo(inputs, events);
        redone++;
        record(events);
    }
    std::map<std::uint32_t, std::vector<float>> steps;
    std::map<std::uint32_t, int> crashes, hits, blows;
    bool is_fight = false;
    int redone = 0;

private:
    void record(const std::vector<RideEvent>& events) {
        if (is_fight) {
            holdTogether(const_cast<World&>(this->world()));
        }
        const World& world = this->world();
        std::vector<float> state = {static_cast<float>(world.random.seed >> 16), static_cast<float>(world.random.seed & 0xFFFF), static_cast<float>(events.size())};
        for (const auto [id, rider] : world.riders) {
            for (const Body* const body : {&rider.machine.body, &rider.body.body}) {
                state.insert(state.end(), {body->pos.x, body->pos.y, body->pos.z, body->vel.x, body->vel.y, body->vel.z, body->quat.x, body->quat.y, body->quat.z, body->quat.w});
            }
            state.insert(state.end(), {rider.machine.health, rider.body.health, rider.machine.desired_roll, rider.machine.crash_timer, rider.machine.wheelie_timer, rider.machine.airborne_timer});
            const RiderAttack& attack = rider.body.attack;
            state.insert(state.end(), {static_cast<float>(attack.move), attack.time, attack.anim_time, static_cast<float>(attack.selected), attack.body.pos.x, attack.body.pos.y, attack.body.pos.z});
        }
        for (const RideEvent& event : events) {
            state.push_back(static_cast<float>(event.kind));
            state.push_back(event.strength);
        }
        steps[world.step] = std::move(state);
        crashes[world.step] = static_cast<int>(std::ranges::count(events, RideEventKind::CRASH, &RideEvent::kind));
        hits[world.step] = static_cast<int>(std::ranges::count_if(events, [](const RideEvent& event) {
            return event.kind == RideEventKind::HIT_WALL || event.kind == RideEventKind::HIT_OBJECT || event.kind == RideEventKind::BIKES_TOUCH;
        }));
        blows[world.step] = static_cast<int>(std::ranges::count_if(events, [](const RideEvent& event) {
            return event.kind == RideEventKind::BLOW || event.kind == RideEventKind::BIKE_KICKED || event.kind == RideEventKind::WHEEL_JAMMED;
        }));
    }
};

// Wild hands for two players, at any moment: every step has to end bit for bit as if it had been done once. On the last two
// tracks they fight.
void testRedoneSteps(Drawing& drawing, const std::string& folder) {
    int crashes = 0, hits = 0, blows = 0;
    struct RedoneRace {
        const char* track;
        bool is_fight;
    };
    constexpr RedoneRace RACES[] = {{"base:track_bumps_n_jumps", false}, {"base:track_milk_run", false}, {"base:track_bayside", false}, {"base:track_the_wall", false},
                                    {"base:track_bayside", true}, {"base:track_milk_run", true}};
    for (const auto& [track, is_fight] : RACES) {
        for (const double rate : {60.0, 37.0, 144.0, 11.0}) {
            RaceChoices choices = choose(track, 2);
            Settings settings = Hands::startSettings();
            RecordedRace<LocalRace> redone(drawing.assets, choices, settings.bugs, 1);
            RecordedRace<OnceRace> once(drawing.assets, choices, settings.bugs, 1);
            redone.is_fight = once.is_fight = is_fight;
            GameUi redone_ui(settings), once_ui(settings);
            RaceScreen redone_screen(drawing, redone, redone_ui, settings, folder + "/settings.txt", choices, nullptr, silentSound());
            RaceScreen once_screen(drawing, once, once_ui, settings, folder + "/settings.txt", choices, nullptr, silentSound());
            constexpr SDL_Scancode RIDE_KEYS[] = {SDL_SCANCODE_A, SDL_SCANCODE_D, SDL_SCANCODE_SPACE, SDL_SCANCODE_LEFT, SDL_SCANCODE_RIGHT, SDL_SCANCODE_RSHIFT};
            std::vector<SDL_Scancode> keys(std::begin(RIDE_KEYS), std::end(RIDE_KEYS));
            if (is_fight) {
                keys = {SDL_SCANCODE_V, SDL_SCANCODE_C, SDL_SCANCODE_X, SDL_SCANCODE_E, SDL_SCANCODE_L, SDL_SCANCODE_K, SDL_SCANCODE_J, SDL_SCANCODE_O};
            }
            std::vector<bool> is_down(keys.size());
            Random random;
            random.seed = 7;
            constexpr Uint64 START = SDL_NS_PER_SECOND;
            Uint64 next_event = START;
            for (RaceScreen* const screen : {&redone_screen, &once_screen}) {
                screen->handleEvent(keyEvent(SDL_SCANCODE_W, true, START));
                screen->handleEvent(keyEvent(SDL_SCANCODE_UP, true, START));
            }
            constexpr double SECONDS = 40;
            for (int picture = 0; picture < SECONDS * rate; picture++) {
                const Uint64 now = START + static_cast<Uint64>(picture * 1e9 / rate);
                for (; next_event <= now; next_event += 1'000'000 + static_cast<Uint64>(RR_rand01(random) * 120e6f)) {
                    const auto key = static_cast<std::size_t>(RR_rand01(random) * (static_cast<float>(keys.size()) - 0.01f));
                    is_down[key] = !is_down[key];
                    redone_screen.handleEvent(keyEvent(keys[key], is_down[key], next_event));
                    once_screen.handleEvent(keyEvent(keys[key], is_down[key], next_event));
                }
                reportAlive();
                redone_screen.moveOn(now);
                once_screen.moveOn(now);
            }
            std::uint32_t first_wrong = 0;
            const std::uint32_t last = once.world().step;  // the other one's last step isn't over yet
            for (std::uint32_t step = 1; step <= last && first_wrong == 0; step++) {
                first_wrong = redone.steps[step] == once.steps[step] ? 0 : step;
                crashes += once.crashes[step];
                hits += once.hits[step];
                blows += once.blows[step];
            }
            std::printf("      %s, %.0f pictures: %u steps, %d done again, first different one %u\n", track, rate, last, redone.redone, first_wrong);
            expect(last > 900 && redone.redone > 100 && first_wrong == 0, "steps that are done again end exactly like steps done once");
        }
    }
    std::printf("      with %d crashes, %d hits and %d blows\n", crashes, hits, blows);
    expect(crashes > 10 && hits > 10 && blows > 10, "crashes, hits and blows among them");
}

// Rides by the road all by itself, so that a test can look at the pictures only.
class RidingRace : public LocalRace {
public:
    using LocalRace::LocalRace;
    void step(std::span<const RiderInput>, std::vector<RideEvent>& events) override {
        const RiderInput input = roadInput(world(), *world().riders.find(ownRiders()[0]), 0);
        LocalRace::step({&input, 1}, events);
        for (const RideEvent& event : events) {
            has_fallen |= event.kind == RideEventKind::CRASH || event.kind == RideEventKind::PUT_BACK;
            if (event.kind == RideEventKind::HIT_WALL || event.kind == RideEventKind::HIT_OBJECT) {
                last_hit = world().step;
            }
        }
    }
    bool has_fallen = false;
    std::uint32_t last_hit = 0;
};

// What a race of the Big Game brings along: the player's name, gang and weapons, and how many ride in each gang.
void testBigGameRace(Drawing& drawing) {
    RaceChoices choices = choose("base:track_milk_run");
    BigGameRide ride;
    ride.name = "Axle";
    ride.gang = Gang::RUMBLERS;  // on a bike of the others
    ride.riders = {4, 3, 0, 2};
    ride.weapons[Weapon::CHAIN] = 2;
    ride.weapons[Weapon::LEAD_PIPE] = 1;
    ride.in_hand = Weapon::CHAIN;
    ride.has_bananas = false;
    choices.computer_riders = {8, 0.3f};
    choices.police = PoliceChoice{2, 0.25f};
    choices.big_game = ride;
    RidingRace race(drawing.assets, choices, Settings().bugs, 1);
    const auto isRight = [&race] {
        const Rider& player = *race.world().riders.find(race.ownRiders()[0]);
        EnumArray<int, Gang, GANG_COUNT> gangs;
        for (const auto [id, rider] : race.world().riders) {
            gangs[rider.gang]++;
        }
        return player.name == "Axle" && player.machine.weapon_count[Weapon::CHAIN] == 2 && player.machine.weapon_count[Weapon::LEAD_PIPE] == 1 && player.body.attack.selected == Weapon::CHAIN &&
               gangs[Gang::RUMBLERS] == 4 && gangs[Gang::THRASHERS] == 3 && gangs[Gang::THRASHERS_2] == 2 && gangs[Gang::COPS] == 2;
    };
    std::vector<RideEvent> events;
    race.step({}, events);
    expect(isRight() && race.canRestart(), "a race of the Big Game has the player's gang and weapons, and as many of each gang as it says");
    constexpr std::uint32_t LONGEST = 15'000;  // steps
    const auto player = [&race]() -> const Rider& { return *race.world().riders.find(race.ownRiders()[0]); };
    const auto isDecided = [&player] { return player().info.finished || player().info.busted || player().info.wrecked; };
    for (std::uint32_t i = 0; i < LONGEST && race.world().race.phase == RacePhase::COUNTDOWN; i++) {
        race.step({}, events);
    }
    expect(race.world().race.phase == RacePhase::RACING && !isDecided() && !race.canRestart(), "once it has started it can't begin anew");
    for (std::uint32_t i = 0; i < LONGEST && !isDecided(); i++) {
        events.clear();
        race.step({}, events);
    }
    std::printf("      place %u after %.1f s, %d rivals downed\n", player().place, player().info.race_time / 100.0, player().rivals_downed);
    expect(isDecided() && !race.canRestart(), "whoever has finished can't take it back");
    expect(std::ranges::none_of(race.world().race.pickups, [](const PickupPlace& place) { return place.kind == PickupKind::BANANA; }), "there are no bananas before level 5");
    race.restart();
    race.step({}, events);
    expect(isRight(), "beginning anew gives the same back");
}

// The setting "Always show cars" only changes the picture. Pictures to look at, and what they cost.
void testAllCars(Drawing& drawing, const std::string& folder) {
    RaceChoices choices = choose("base:track_milk_run");
    choices.computer_riders.count = 6;
    choices.vehicles_per_km = 9;
    // The camera stays high over the road where the first ones stand.
    std::vector<Vec3f> planned;
    {
        const Hands ride(drawing, choices, folder);
        const World& world = ride.world();
        for (const PlannedVehicle& next : plannedVehicles(world, *world.content.tracks.find(world.track)->path, drawing.assets.world)) {
            if (next.car) {
                planned.push_back(next.car->body.pos);
            }
        }
    }
    expect(planned.size() > 5, "the race knows its vehicles before it starts");
    const Vec3f eye = planned[0], to = planned[1];
    const fs::path mods = modsWith(folder, "watcher", std::format(R"(
        world.addDrawing("watcher:camera", function(view) draw.setCamera({}, {}, {}, {}, {}, {}) end)
    )", eye.x + (eye.x - to.x) * 0.3f, eye.y + (eye.y - to.y) * 0.3f, eye.z + 14, to.x, to.y, to.z));
    std::array<World, 2> worlds;
    std::array<Picture, 2> at_start;
    for (const bool is_on : {false, true}) {
        Hands ride(drawing, choices, folder, 60, mods);
        ride.settings.always_show_cars = is_on;
        ride.settings.draw_distance = 2;
        ride.settings.detail_distance = 2;
        ride.settings.aspect_ratio = 1;
        drawing.renderer->setSettings(renderSettings(ride.settings));
        ride.race.hands = [&](const Rider& rider, std::size_t) { return roadInput(ride.world(), rider, 0); };
        ride.waitForStart();
        at_start[is_on ? 1 : 0] = ride.look(1280, 720);
        for (int i = 0; i < 8; i++) {
            savePicture(ride.look(1280, 720), std::format("{}/cars_{}_{}_1280x720.ppm", folder, is_on ? "on" : "off", i));
            ride.go(4);
        }
        worlds[is_on ? 1 : 0] = ride.world();
        ride.race.edit([](World& world, const WorldMap&) {
            world.sky.sun_height = -36;
            world.road_lights = {true, true, true};
        });
        ride.go(0.5);
        savePicture(ride.look(1280, 720), std::format("{}/cars_{}_night_1280x720.ppm", folder, is_on ? "on" : "off"));
        double draw_ms = 0;
        constexpr int PICTURES = 1000;
        for (int i = 0; i < PICTURES; i++) {
            const Uint64 start = SDL_GetTicksNS();
            ride.drawAt(ride.now() + 1'000'000);
            draw_ms += static_cast<double>(SDL_GetTicksNS() - start) / 1e6;
        }
        std::printf("      always show cars %s: %.2f ms for each picture\n", is_on ? "on" : "off", draw_ms / PICTURES);
    }
    expect(at_start[0].pixels != at_start[1].pixels, "the cars stand there from the start");
    const auto place = [](const World& world) { return world.riders.find({0, 1})->machine.body.pos; };
    const Vec3f a = place(worlds[0]), b = place(worlds[1]);
    expect(worlds[0].step == worlds[1].step && worlds[0].random.seed == worlds[1].random.seed && worlds[0].vehicles.size() == worlds[1].vehicles.size() && a.x == b.x && a.y == b.y,
           "a race goes the same way whether one sees all cars or not");
}

// Whoever is wrecked in the Big Game goes straight on to the page that says so. In other races the others ride on, and he watches them.
void testWrecked(Drawing& drawing, const std::string& folder) {
    RaceChoices choices = choose("base:track_milk_run");
    choices.computer_riders.count = 6;
    choices.vehicles_per_km = 9;
    const auto wreck = [](Hands& ride) {
        ride.waitForStart();
        ride.key(SDL_SCANCODE_UP, true);
        ride.go(6);
        ride.race.edit([](World& world, const WorldMap&) {
            for (auto [id, rider] : world.riders) {
                if (rider.control == RiderControl::PLAYER) {
                    rider.machine.health = -1;
                    rider.wish = StateOrder::PUT_BACK;
                }
            }
        });
        ride.go(0.2);
        expect(ride.rider().info.wrecked, "a bike beyond repair is out");
    };
    {
        RaceChoices big_game = choices;
        big_game.big_game.emplace();
        big_game.big_game->name = "Axle";
        big_game.big_game->riders = {3, 3, 0, 0};
        Hands ride(drawing, big_game, folder);
        expect(ride.world().rules.is_big_game, "scripts can know that it is the Big Game");
        wreck(ride);
        expect(ride.screen.isDone() && ride.screen.hasEnded() && ride.screen.menu() == nullptr, "in the Big Game his race is over at once, without the list");
    }
    Hands ride(drawing, choices, folder);
    wreck(ride);
    const auto shownName = [&ride] {
        s_drawn.clear();
        watchDrawnText(onDrawnText);
        ride.screen.frame(0, 1280, 720);
        watchDrawnText(nullptr);
        for (const auto [id, rider] : ride.world().riders) {
            const std::string text = langText("race.watching", {{"name", rider.name}});
            if (std::ranges::any_of(s_drawn, [&](const auto& drawn) { return drawn.text == text; })) {
                return rider.name;
            }
        }
        return std::string();
    };
    expect(!ride.screen.isDone() && ride.world().race.phase == RacePhase::RACING, "in other races it goes on");
    ride.go(2);
    const std::string first = shownName();
    ride.picture("wrecked_watching");
    ride.key(SDL_SCANCODE_RIGHT, true);
    ride.go(0.2);
    ride.key(SDL_SCANCODE_RIGHT, false);
    ride.go(0.2);
    const std::string second = shownName();
    ride.key(SDL_SCANCODE_LEFT, true);
    ride.go(0.2);
    ride.key(SDL_SCANCODE_LEFT, false);
    ride.go(0.2);
    expect(!first.empty() && !second.empty() && first != second && shownName() == first, std::format("he watches {}, then {}, and back", first, second).c_str());
    for (int i = 0; i < 100 && ride.screen.menu() == nullptr; i++) {
        ride.go(5);
    }
    const auto finished = std::ranges::count_if(ride.world().race.order, [&](const TrackPos& place) { return ride.world().riders.find(place.rider)->info.finished; });
    expect(ride.screen.menu() != nullptr && ride.screen.hasEnded() && finished >= 1, std::format("until the others are in: {} finished, after {:.0f} s", finished, ride.world().race.time).c_str());
}

// The largest and the usual change of a movement from one picture to the next. Even movement changes little.
struct Smoothness {
    void add(const Vec3f& place) {
        if (m_count >= 2) {
            const Vec3f now = RR_vec3Sub(place, m_last), before = RR_vec3Sub(m_last, m_before_last);
            const float change = RR_vec3Distance(now, before);
            most_change = std::max(most_change, change);
            most_way = std::max(most_way, RR_vec3Length(now));
            changes += change;
            ways += RR_vec3Length(now);
            number++;
        }
        m_before_last = m_last;
        m_last = place;
        m_count++;
    }
    void pause() { m_count = 0; }
    float usualWay() const { return number > 0 ? ways / static_cast<float>(number) : 0; }
    float usualChange() const { return number > 0 ? changes / static_cast<float>(number) : 0; }

    float most_change = 0, most_way = 0, changes = 0, ways = 0;
    int number = 0;

private:
    Vec3f m_last, m_before_last;
    int m_count = 0;
};

// Where a place is in a picture 1080 rows high, from its middle. Without the original's stretching.
Vec3f onScreen(const Camera& camera, const Vec3f& place) {
    const Vec3f eye = {static_cast<float>(camera.eye.x), static_cast<float>(camera.eye.y), static_cast<float>(camera.eye.z)};
    const Vec3f way = RR_vec3Sub(place, eye);
    Vec3f right = RR_vec3Cross(camera.forward, camera.up);
    RR_vec3Normalize(right);
    const Vec3f up = RR_vec3Cross(right, camera.forward);
    const float scale = 540 / std::tan(camera.view_angle * PI / 360) / RR_vec3Dot(way, camera.forward);
    return {RR_vec3Dot(way, right) * scale, RR_vec3Dot(way, up) * scale, 0};
}

// 144 pictures and far fewer steps a second: the bike, its place in the picture, the camera and a point of the road ahead
// have to move evenly, in a curve and over a jump.
void testSmoothPictures(Drawing& drawing, const std::string& folder) {
    enum { CURVE, JUMP, PARTS };
    enum { BIKE, EYE, BIKE_ON_SCREEN, STEPS_ONLY, WATCHED };
    constexpr const char* PART_NAMES[] = {"curve", "jump"};
    constexpr const char* NAMES[] = {"the bike, m", "the camera, m", "the bike in the picture, px", "the bike if only steps were drawn, m"};
    for (const PhysicsChoice& physics : PHYSICS_CHOICES) {
        const int steps = physics.steps_per_second;
        RaceChoices choices = choose("base:track_bumps_n_jumps");
        choices.physics = physics;
        Settings settings = Hands::startSettings();
        RidingRace race(drawing.assets, choices, settings.bugs, 1);
        GameUi ui(settings);
        RaceScreen screen(drawing, race, ui, settings, folder + "/settings.txt", choices, nullptr, silentSound());
        std::array<std::array<Smoothness, WATCHED>, PARTS> seen;
        int listed[PARTS] = {};
        const RiderId player = race.ownRiders()[0];
        int last_part = -1;
        int hits = 0;
        bool is_told = false;
        for (int picture = 0; picture < 144 * 40; picture++) {
            reportAlive();
            screen.moveOn(SDL_NS_PER_SECOND + static_cast<Uint64>(picture * 1e9 / 144));
            const Rider& rider = *race.world().riders.find(player);
            const Bike& bike = rider.machine;
            if (race.has_fallen || bike.tumbling) {
                break;  // a fall has another camera
            }
            // A wall stops a bike at once, so that isn't even either.
            const bool was_hit = race.last_hit != 0 && race.world().step < race.last_hit + 3;
            const bool turns_over = std::fabs(bike.body.euler.x) > 1.2f;
            hits += was_hit ? 1 : 0;
            const int part = was_hit || turns_over ? -1 : bike.state == BikeState::AIRBORNE ? JUMP : std::fabs(bike.body.euler.x) > 0.25f && bike.body.speed > 20 ? CURVE : -1;
            if (part < 0 || part != last_part) {
                for (Smoothness& one : seen[static_cast<std::size_t>(std::max(last_part, 0))]) {
                    one.pause();
                }
            }
            last_part = part;
            if (part < 0) {
                continue;
            }
            const View view = screen.frame(0).views[0];
            const Vec3d& drawn = view.only_here->instances[0].position;
            const Vec3f place = {static_cast<float>(drawn.x), static_cast<float>(drawn.y), static_cast<float>(drawn.z)};
            const Vec3f eye = {static_cast<float>(view.camera.eye.x), static_cast<float>(view.camera.eye.y), static_cast<float>(view.camera.eye.z)};
            const Vec3f spot = onScreen(view.camera, place);
            const auto index = static_cast<std::size_t>(part);
            seen[index][BIKE].add(place);
            seen[index][EYE].add(eye);
            seen[index][BIKE_ON_SCREEN].add(spot);
            seen[index][STEPS_ONLY].add(bike.draw_rear_pos);
            if (seen[index][EYE].most_change > 0.05f && !is_told) {
                is_told = true;
                std::printf("      uneven at step %u, %s: speed %.1f, lean %.2f, wheels %d %d\n", race.world().step, PART_NAMES[part], bike.body.speed, bike.body.euler.x,
                            static_cast<int>(bike.wheel[WheelPlace::FRONT].state), static_cast<int>(bike.wheel[WheelPlace::REAR].state));
            }
            if (steps == RaceRules{}.steps_per_second && listed[part]++ < 14) {
                std::printf("      %-5s picture %4d: bike %.3f %.3f %.3f, in the picture %.1f %.1f, camera %.3f %.3f %.3f\n", PART_NAMES[part], picture, place.x, place.y,
                            place.z, spot.x, spot.y, eye.x, eye.y, eye.z);
            }
        }
        std::printf("      %d steps%s: %d pictures left out after hits, last step %u%s\n", steps, physics.has_n64_jumps ? " with N64 jumps" : "", hits, race.world().step, race.has_fallen ? ", he fell" : "");
        for (std::size_t part = 0; part < PARTS; part++) {
            for (std::size_t i = 0; i < WATCHED; i++) {
                const Smoothness& one = seen[part][i];
                std::printf("      %d steps, %s, %s: %d pictures, moves by %.3f (most %.3f), which changes by %.3f (most %.3f)\n", steps, PART_NAMES[part], NAMES[i],
                            one.number, one.usualWay(), one.most_way, one.usualChange(), one.most_change);
            }
            const auto& [bike, camera, spot, only_steps] = seen[part];
            if (part == JUMP && steps > 30 && !physics.has_n64_jumps) {
                continue;  // hardly any
            }
            expect(bike.number > 20, "there are enough pictures to look at");
            expect(bike.most_change < bike.usualWay() * 0.25f && camera.most_change < camera.usualWay() * 0.25f, "bike and camera move evenly from picture to picture");
            expect(spot.most_way < 12, "and the bike doesn't shake in the picture");
        }
    }
}

// Steering that never rests, by mouse, with 60 pictures a second: how evenly the bike leans, how long it takes to lean, and
// how long the PC works for a picture.
template <typename Race>
Smoothness rideByMouse(Drawing& drawing, const std::string& folder, double& lean_ms, double& work_ms) {
    RaceChoices choices = choose("base:track_milk_run");
    choices.players[0].device = DEVICE_MOUSE;
    Settings settings = Hands::startSettings();
    Smoothness lean;
    const auto steer = [](RaceScreen& screen, double way, Uint64 time) {
        SDL_Window* const window = screen.windows()[0]->window();
        int width = 0;
        SDL_GetWindowSize(window, &width, nullptr);
        SDL_Event event = {};
        event.type = SDL_EVENT_MOUSE_MOTION;
        event.motion.windowID = SDL_GetWindowID(window);
        event.motion.x = static_cast<float>(width * (0.5 + 0.35 * way));
        event.common.timestamp = time;
        screen.handleEvent(event);
    };
    const auto at = [](double seconds) { return SDL_NS_PER_SECOND + static_cast<Uint64>(seconds * 1e9); };
    const auto leanOf = [](RaceScreen& screen) {
        return RR_quatRotate(screen.frame(0).views[0].only_here->instances[0].rotation, Vec3f{0, 0, 1});
    };
    {
        Race race(drawing.assets, choices, settings.bugs, 1);
        GameUi ui(settings);
        RaceScreen screen(drawing, race, ui, settings, folder + "/settings.txt", choices, nullptr, silentSound());
        screen.handleEvent(keyEvent(SDL_SCANCODE_W, true, at(0)));
        Uint64 most = 0;
        for (int picture = 0; picture < 60 * 14; picture++) {
            const double seconds = picture / 60.0;
            reportAlive();
            if (seconds > 7) {
                steer(screen, std::sin((seconds - 7) * 5) * 0.6, at(seconds) - 1'000'000);
            }
            const Uint64 before = SDL_GetTicksNS();
            screen.moveOn(at(seconds));
            most = std::max(most, SDL_GetTicksNS() - before);
            if (seconds > 7 && !race.world().riders.find(race.ownRiders()[0])->machine.tumbling) {
                lean.add(leanOf(screen));
            }
        }
        work_ms = static_cast<double>(most) / 1e6;
    }
    // Until the bike leans by 3 degrees after the mouse is pushed over, on the average of all moments within a step.
    double sum = 0;
    constexpr int TRIES = 12;
    for (int i = 0; i < TRIES; i++) {
        std::vector<Vec3f> seen[2];
        const double push = 8 + i * 0.04 / TRIES;
        for (int pushes = 0; pushes < 2; pushes++) {
            Race race(drawing.assets, choices, settings.bugs, 1);
            GameUi ui(settings);
            RaceScreen screen(drawing, race, ui, settings, folder + "/settings.txt", choices, nullptr, silentSound());
            screen.handleEvent(keyEvent(SDL_SCANCODE_W, true, at(0)));
            if (pushes == 1) {
                steer(screen, 1, at(push));
            }
            for (int picture = 0; picture < 60 * 9; picture++) {
                reportAlive();
                screen.moveOn(at(picture / 60.0));
                seen[pushes].push_back(picture < 60 * 8 ? Vec3f{} : leanOf(screen));
            }
        }
        std::size_t picture = 0;
        while (picture + 1 < seen[0].size() && RR_vec3Distance(seen[0][picture], seen[1][picture]) < 0.052f) {
            picture++;
        }
        sum += static_cast<double>(picture) / 60 - push;
    }
    lean_ms = sum / TRIES * 1000;
    return lean;
}

// Whoever holds a wheelie is thrown off, as on the N64.
void testWheelies(Drawing& drawing) {
    int thrown = 0;
    constexpr int RIDES = 60;
    for (int ride = 0; ride < RIDES; ride++) {
        RaceChoices choices = choose(ride % 2 == 0 ? "base:track_milk_run" : "base:track_bumps_n_jumps");
        LocalRace race(drawing.assets, choices, Settings{}.bugs, static_cast<std::uint32_t>(ride + 1));
        const Rider& rider = *race.world().riders.find(race.ownRiders()[0]);
        const auto steps = static_cast<std::uint32_t>(race.world().rules.steps_per_second);
        std::uint32_t held = 0;
        for (std::uint32_t step = 0; step < 60 * steps && held < 10 * steps; step++) {
            const bool can_start = race.world().race.phase == RacePhase::RACING && race.world().phase_steps > 5 * steps + static_cast<std::uint32_t>(ride) * 3 &&
                                   rider.machine.state == BikeState::RIDING && rider.machine.body.speed > 15;
            RiderInput input = roadInput(race.world(), rider, 0);
            if (held > 0 || can_start) {
                held++;
                input.throttle = 255;
                input.buttons = {RideButton::WHEELIE};
            }
            std::vector<RideEvent> events;
            race.step({&input, 1}, events);
            if (held > 0 && std::ranges::count(events, RideEventKind::CRASH, &RideEvent::kind) > 0) {
                thrown++;
                break;
            }
        }
        reportAlive();
    }
    std::printf("      %d of %d held wheelies end in a fall within 10 seconds\n", thrown, RIDES);
    expect(thrown >= RIDES * 95 / 100, "whoever holds a wheelie is thrown off");
}

void testLeaning(Drawing& drawing, const std::string& folder) {
    double lean_once = 0, lean_now = 0, work_once = 0, work_now = 0;
    const Smoothness once = rideByMouse<OnceRace>(drawing, folder, lean_once, work_once);
    const Smoothness now = rideByMouse<LocalRace>(drawing, folder, lean_now, work_now);
    std::printf("      steps done once:  leaning takes %.0f ms; a picture's lean changes by %.4f (most %.4f) of %.4f; at most %.2f ms of work\n", lean_once, once.usualChange(), once.most_change, once.usualWay(), work_once);
    std::printf("      steps done again: leaning takes %.0f ms; a picture's lean changes by %.4f (most %.4f) of %.4f; at most %.2f ms of work\n", lean_now, now.usualChange(), now.most_change, now.usualWay(), work_now);
    expect(lean_now < lean_once - 20, "the bike leans at least half a step sooner");
    expect(now.usualChange() < once.usualChange() * 1.2f && now.most_change < once.most_change * 1.2f, "and as evenly");
}

// From a key to the first picture that shows it.
void testDelay(Drawing& drawing, const std::string& folder) {
    for (const PhysicsChoice& physics : PHYSICS_CHOICES) {
        const int steps = physics.steps_per_second;
        constexpr double PICTURES = 144;
        double most = 0, sum = 0;
        constexpr int TRIES = 24;
        for (int i = 0; i < TRIES; i++) {
            RaceChoices choices = choose("base:track_milk_run");
            choices.physics = physics;
            // The same race twice: once with the key. The first picture that differs shows it.
            const auto ride = [&](bool presses, std::vector<float>& turns) {
                Settings settings = Hands::startSettings();
                LocalRace race(drawing.assets, choices, settings.bugs, 1);
                GameUi ui(settings);
                RaceScreen screen(drawing, race, ui, settings, folder + "/settings.txt", choices, nullptr, silentSound());
                const auto at = [](double seconds) { return SDL_NS_PER_SECOND + static_cast<Uint64>(seconds * 1e9); };
                screen.handleEvent(keyEvent(SDL_SCANCODE_W, true, at(0)));
                if (presses) {
                    screen.handleEvent(keyEvent(SDL_SCANCODE_D, true, at(8 + i / 24.0 * 0.0588)));
                }
                for (int picture = 0; picture < static_cast<int>(8.5 * PICTURES); picture++) {
                    screen.moveOn(at(picture / PICTURES));
                    turns.push_back(picture > 7.9 * PICTURES ? screen.frame(0).views[0].only_here->instances[0].rotation.x : 0);
                }
            };
            std::vector<float> without, with;
            ride(false, without);
            ride(true, with);
            const auto differs = std::ranges::mismatch(without, with).in1 - without.begin();
            const double delay = static_cast<double>(differs) / PICTURES - 8 - i / 24.0 * 0.0588;
            most = std::max(most, delay);
            sum += delay;
            reportAlive();
        }
        std::printf("      %d steps a second: a key shows after %.0f ms, at most %.0f, with 144 pictures\n", steps, sum / TRIES * 1000, most * 1000);
        expect(most > 0 && most < 2.1 / PICTURES, "a key shows in the next picture, however long a step is");
    }
}

// The Controls page while a race stands still behind it.
void testSetupInRace(Hands& ride) {
    SettingsMenu& menu = ride.screen.menu()->settingsMenu();
    const PlayerTabs& tabs = menu.playerTabs();
    const auto clickControl = [&](int input, int column) {
        menu.scrollTo(menu.findControl(input));
        ride.click(menu.controlRect(menu.findControl(input), column));
    };
    ride.click(menu.tabRect(TAB_CONTROLS));
    ride.mouse({tabs.tabRect(0).x + 50, tabs.tabRect(0).y + 50});
    const bool is_player_lit = highlightsOf(menu) == std::vector<std::string>{"player 0"};
    ride.mouse({menu.tabRect(TAB_AUDIO).x + 50, menu.tabRect(TAB_AUDIO).y + 20});
    expect(is_player_lit && highlightsOf(menu) == std::vector{"tab " + std::to_string(TAB_AUDIO)}, "either a player's tab or a section is highlighted");
    ride.click(tabs.addRect());
    expect(ride.choices.player_count == 2 && ride.world().riders.size() == ride.race.world().riders.size() && ride.race.ownRiders().size() == 1,
           "a player who is added counts for the next race");
    s_drawn.clear();
    watchDrawnText(onDrawnText);
    ride.screen.frame(0, 1280, 720);
    watchDrawnText(nullptr);
    expect(std::ranges::any_of(s_drawn, [](const ShownText& drawn) { return langText("settings.controls.next_race").starts_with(drawn.text) && drawn.text.size() > 8; }), "and it says so");
    ride.picture("race_players");
    ride.click(tabs.tabRect(0));
    clickControl(N64_Z, 0);
    ride.tap(SDL_SCANCODE_U);
    ride.picture("race_player");
    expect(ride.settings.controls.players[0].keys[N64_Z] == SDL_SCANCODE_U, "a key is changed during the race");
    ride.tap(SDL_SCANCODE_ESCAPE);
    ride.click(tabs.crossRect(1));
    expect(ride.choices.player_count == 1 && ride.race.ownRiders().size() == 1 && ride.settings.controls.players[0].keys[N64_Z] == SDL_SCANCODE_U,
           "removing the other one again leaves it");
}

void testRace(Drawing& drawing, const std::string& folder) {
    Hands ride(drawing, choose("base:track_milk_run"), folder);
    ride.go(2.5);
    ride.picture("race_countdown");
    ride.key(SDL_SCANCODE_W, true);
    ride.waitForStart();
    expect(ride.world().race.phase == RacePhase::RACING, "the countdown ends");
    ride.go(5);
    expect(ride.speed() > 15, "W rides off");
    std::printf("      %.0f mph after 5 seconds\n", ride.speed() * 2.237f);
    ride.picture("race_ride");
    ride.settings.aspect_ratio = 1;
    drawing.renderer->setSettings(renderSettings(ride.settings));
    ride.picture("race_ride_wide");
    ride.settings.aspect_ratio = 0;
    drawing.renderer->setSettings(renderSettings(ride.settings));

    // Pause: by key, button and mouse.
    ride.key(SDL_SCANCODE_W, false);
    ride.tap(SDL_SCANCODE_ESCAPE);
    expect(ride.screen.menu() != nullptr, "Escape opens the menu");
    const std::uint32_t step = ride.world().step;
    ride.go(1);
    expect(ride.world().step == step, "and the race stands still");
    ride.picture("race_pause");
    ride.tap(SDL_SCANCODE_ESCAPE);
    ride.go(0.5);
    expect(ride.screen.menu() == nullptr && ride.world().step > step, "Escape again goes on");
    ride.mouse({700, 600});
    ride.click(RaceScreen::pauseButtonRect(ride.screen.windows()[0]->width()), 0.5f);
    expect(ride.screen.menu() == nullptr, "moving the mouse shows no pause button");
    ride.picture("race_pause_button");
    ride.click(RaceScreen::pauseButtonRect(ride.screen.windows()[0]->width()), 0.5f);
    expect(ride.screen.menu() != nullptr, "a click does, and the next one on it pauses");
    ride.mouse({700, 600}, SDL_BUTTON_RIGHT);
    expect(ride.screen.menu() == nullptr, "right click goes on");
    ride.mouse({700, 600}, SDL_BUTTON_RIGHT);
    expect(ride.screen.menu() != nullptr, "and pauses");

    // The camera.
    ride.clickRow("main.options");
    ride.clickRow("race.pause.camera");
    const Vec3d eye_before = ride.eye();
    ride.clickRow("race.camera.distance", 0.75f);
    ride.go(1);
    ride.clickRow("race.camera.height", 0.75f);
    ride.go(1);
    const Vec3d eye = ride.eye();
    const std::uint32_t paused_step = ride.world().step;
    expect(std::hypot(eye.x - eye_before.x, eye.y - eye_before.y, eye.z - eye_before.z) > 0.2, "the camera moves while the race stands still");
    ride.picture("race_camera");
    expect(ride.world().step == paused_step, "drawing it changes nothing");
    ride.clickRow("race.camera.reset");
    ride.clickRow("race.camera.done");

    // The settings, with the bugs of this race.
    ride.clickRow("race.pause.settings");
    SettingsMenu& menu = ride.screen.menu()->settingsMenu();
    expect(menu.isOpen(), "the settings open over the race");
    ride.click(menu.tabRect(TAB_BUGS), 0.5f);
    ride.picture("race_settings");
    menu.scrollTo(menu.findRow(langText("bugs.rear_ground_test")));
    const int bug_row = menu.findRow(langText("bugs.rear_ground_test"));
    ride.click(menu.choiceRectsOf(menu.row(bug_row), bug_row)[0]);
    expect(!ride.world().bugs.has(OriginalBug::REAR_GROUND_TEST) && ride.world().bugs.has(OriginalBug::HITS_WITHOUT_FRICTION), "a bug of the race changes at once");
    expect(!loadSettings(folder + "/settings.txt").bugs.has(OriginalBug::REAR_GROUND_TEST), "and is saved");
    for (int tab = 0; tab < TAB_COUNT; tab++) {
        ride.click(menu.tabRect(tab), 0.5f);
        ride.picture("race_settings_" + std::to_string(tab));
    }
    testSetupInRace(ride);
    ride.tap(SDL_SCANCODE_ESCAPE);
    expect(!menu.isOpen() && ride.screen.menu() != nullptr, "Escape goes back to the pause menu");

    ride.clickRow("race.pause.restart");
    expect(ride.screen.menu() == nullptr && ride.world().race.phase == RacePhase::COUNTDOWN && ride.world().step < 10, "Restart begins with the countdown");
    ride.waitForStart();
    ride.key(SDL_SCANCODE_U, true);
    ride.go(2);
    ride.key(SDL_SCANCODE_U, false);
    expect(ride.speed() > 5, "the changed key is the throttle at once");
    ride.tap(SDL_SCANCODE_ESCAPE);
    ride.clickRow("race.pause.quit");
    expect(ride.screen.isDone(), "Leave leaves");
}

// Rides a whole race by the road, through the same door as the player: his keys.
void testFinish(Drawing& drawing, const std::string& folder) {
    Hands ride(drawing, choose("base:track_pit_of_despair", 1, GameMode::ONE_LAP), folder, 60);
    std::map<SDL_Scancode, bool> held;
    const auto hold = [&](SDL_Scancode code, bool down) {
        if (held[code] != down) {
            held[code] = down;
            ride.key(code, down);
        }
    };
    ride.waitForStart();
    for (int i = 0; i < 60 * 240 && !ride.screen.isRaceOver(); i++) {
        const RiderInput wanted = roadInput(ride.world(), ride.rider(), 0);
        ride.axis(PAD_1, SDL_GAMEPAD_AXIS_LEFTX, 0);
        hold(SDL_SCANCODE_W, wanted.throttle > 0);
        hold(SDL_SCANCODE_S, wanted.buttons.has(RideButton::BRAKE));
        hold(SDL_SCANCODE_A, wanted.steer < -25);
        hold(SDL_SCANCODE_D, wanted.steer > 25);
        ride.go(0);
        if (i == 60 * 12) {
            ride.picture("race_circuit");
        }
        if (ride.rider().info.finished && ride.world().race.phase == RacePhase::RACING && !held[SDL_SCANCODE_F12]) {
            held[SDL_SCANCODE_F12] = true;  // only once
            ride.picture("race_finished");
        }
    }
    expect(ride.rider().info.finished && ride.screen.isRaceOver(), "a race ridden with keys gets to the finish and the results");
    ride.go(2);
    ride.picture("race_end");
    expect(!ride.screen.isDone(), "which stay");
    ride.tap(SDL_SCANCODE_RETURN);
    std::printf("      one lap in %s\n", raceTimeText(ride.rider().info.race_time).c_str());
    expect(ride.screen.isDone() && ride.screen.hasEnded(), "and then the race is left");
}

// A gamepad that only SDL knows, and that remembers how it is shaken.
class FakeGamepad {
public:
    FakeGamepad() {
        SDL_VirtualJoystickDesc wanted;
        SDL_INIT_INTERFACE(&wanted);
        wanted.type = SDL_JOYSTICK_TYPE_GAMEPAD;
        wanted.naxes = SDL_GAMEPAD_AXIS_COUNT;
        wanted.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
        wanted.name = "ride_test";
        wanted.userdata = this;
        wanted.Rumble = [](void* self, Uint16 low, Uint16 high) {
            static_cast<FakeGamepad*>(self)->is_shaking = low > 0 || high > 0;
            if (low > 0) {
                static_cast<FakeGamepad*>(self)->strength = low;
            }
            return true;
        };
        id = SDL_AttachVirtualJoystick(&wanted);
        expect(id != 0 && SDL_OpenGamepad(id) != nullptr, "SDL has a gamepad for the test");
    }
    ~FakeGamepad() {
        SDL_CloseGamepad(SDL_GetGamepadFromID(id));
        SDL_DetachVirtualJoystick(id);
    }
    FakeGamepad(const FakeGamepad&) = delete;
    FakeGamepad& operator=(const FakeGamepad&) = delete;

    int device() const {
        const std::vector<SDL_JoystickID> all = connectedGamepads();
        return DEVICE_GAMEPAD + static_cast<int>(std::ranges::find(all, id) - all.begin());
    }

    SDL_JoystickID id = 0;
    bool is_shaking = false;
    Uint16 strength = 0;  // of the last time that it shook
};

// A pack of riders with their lamps on at several times of the day: pictures of the start and of the ride.
void testPackAtDusk(Drawing& drawing, const std::string& folder) {
    for (const int sun_height : {45, 10, 3, -4, -24}) {
        RaceChoices choices = choose("base:track_milk_run", 1);
        choices.computer_riders.count = 12;
        choices.vehicles_per_km = 10;
        choices.sun_height = static_cast<float>(sun_height);
        Hands ride(drawing, choices, folder);
        ride.settings.has_sunlight = true;
        drawing.renderer->setSettings(renderSettings(ride.settings));
        ride.race.hands = [&](const Rider& rider, std::size_t) { return roadInput(ride.world(), rider, 0); };
        ride.waitForStart();
        savePicture(ride.look(960, 720), std::format("{}/pack_{}_start.ppm", folder, sun_height));
        ride.go(5);
        savePicture(ride.look(960, 720), std::format("{}/pack_{}_ride.ppm", folder, sun_height));
    }
}

// A car's lamps light the road behind a hundred bikes too, though each of those has two lamps that are nearer.
void testLampsBehindPack(Drawing& drawing, const std::string& folder) {
    std::map<int, int> lit;  // by the number of bikes: how many pixels the car's lamps change
    for (const int bikes : {0, 100}) {
        RaceChoices choices = choose("base:track_milk_run", 1);
        choices.computer_riders.count = 0;
        choices.vehicles_per_km = choices.people_per_km = 0;
        choices.sun_height = 10;
        Hands ride(drawing, choices, folder);
        ride.settings.has_sunlight = true;
        drawing.renderer->setSettings(renderSettings(ride.settings));
        ride.waitForStart();
        World& world = const_cast<World&>(ride.world());
        const Body& own = ride.rider().machine.body;
        const float heading = std::atan2(own.axes.x.y, own.axes.x.x);
        const auto placeAt = [&](float ahead, float left) { return RR_vec3Add(own.pos, RR_vec3Add(RR_vec3Scale(own.axes.x, ahead), RR_vec3Scale(own.axes.y, left))); };
        const auto& models = world.content.things->placed_models;
        const auto model = std::ranges::find(models, *modelOfBike(ride.rider().bike));
        expect(model != models.end(), "a parked bike has a model");
        for (int i = 0; i < bikes; i++) {  // on both sides, so that the car is seen between them
            const float left = (i % 2 == 0 ? 1.0f : -1.0f) * (5 + static_cast<float>(i / 2 % 5));
            const ObjectId bike = addObject(world, static_cast<int>(model - models.begin()), placeAt(6 + 4 * static_cast<float>(i / 10), left), heading);
            world.objects.find(bike)->lights.set(ALL_LAMPS, true);
        }
        const VehicleId car = addFreeCar(world, 0, RR_vec3Add(placeAt(60, 0), {0, 0, 0.5f}), heading + PI);
        ride.go(3);
        const auto look = [&](bool is_on) {
            world.vehicles.find(car)->lights.set(ALL_LAMPS, is_on);
            ride.go(0.1);
            const Picture picture = ride.look(1280, 720);
            savePicture(picture, std::format("{}/behind_{}_{}.ppm", folder, bikes, is_on ? "on" : "off"));
            return picture;
        };
        const Picture off = look(false), on = look(true);
        for (std::size_t i = 0; i < on.pixels.size(); i += 4) {
            lit[bikes] += on.pixels[i] > off.pixels[i] + 8 ? 1 : 0;
        }
    }
    std::printf("      the car lights %d pixels, behind the bikes %d\n", lit[0], lit[100]);
    expect(lit[0] > 200 && lit[100] * 10 > lit[0] * 7 && lit[100] * 10 < lit[0] * 13, "the lamps of a car light the road behind many bikes too");
}

// Every bike cut into its loose pieces, each an object where it belongs, looks as before. And a rider's bike can lose some.
void testLoosePieces(Drawing& drawing, const std::string& folder) {
    RaceChoices choices = choose("base:track_milk_run", 1);
    choices.computer_riders.count = 0;
    choices.vehicles_per_km = choices.people_per_km = 0;
    Hands ride(drawing, choices, folder);
    drawing.renderer->setSettings(renderSettings(ride.settings));
    ride.waitForStart();
    ride.go(3);
    World& world = const_cast<World&>(ride.world());
    const Body& own = ride.rider().machine.body;
    const auto& models = world.content.things->placed_models;
    const auto different = [](const Picture& a, const Picture& b) {
        int count = 0;
        for (std::size_t i = 0; i < a.pixels.size(); i++) {
            count += std::abs(a.pixels[i] - b.pixels[i]) > 24 ? 1 : 0;
        }
        return count;
    };
    const Vec3f place = RR_vec3Add(RR_vec3Add(own.pos, RR_vec3Scale(own.axes.x, 2.5f)), {0, 0, 0.6f});
    const auto look = [&] {
        ride.go(0.1);
        return ride.look(640, 480);
    };
    const Picture empty = look();
    int worst = 0;
    for (const auto& [id, kind] : world.content.bikes) {
        const std::optional<TextId> model = modelOfBike(id);
        const auto number = model ? std::ranges::find(models, *model) : models.end();
        if (number == models.end()) {
            continue;
        }
        const int object_kind = static_cast<int>(number - models.begin());
        const ObjectId whole = addObject(world, object_kind, place, std::atan2(own.axes.x.y, own.axes.x.x) + 1.2f);
        world.objects.find(whole)->is_solid = false;
        world.objects.find(whole)->lights.set(lightBit(LightKind::BLINKER), false);  // the police's glow only on a whole bike
        const Picture before = look();
        const MovingObject bike = *world.objects.find(whole);
        const std::vector<PlacedPiece> pieces = piecesOf(world, bike);
        removeObject(world, whole);
        std::vector<ObjectId> loose;
        for (std::size_t i = 0; i < pieces.size(); i++) {
            loose.push_back(addObject(world, object_kind, pieces[i].place, 0));
            MovingObject& piece = *world.objects.find(loose.back());
            piece.turn = piece.turn_next = bike.turn;
            piece.is_solid = false;
            piece.lights = bike.lights;
            showOnly(world, piece, 1u << i);
        }
        const Picture cut = look();
        const int wrong = different(before, cut), all = different(before, empty);
        worst = std::max(worst, wrong);
        expect(all > 2000 && wrong * 100 < all, (id.text() + " looks the same when it is cut into its pieces").c_str());
        // Apart from each other, from its middle outwards.
        for (std::size_t i = 0; i < pieces.size(); i++) {
            MovingObject& piece = *world.objects.find(loose[i]);
            piece.pos_next = RR_vec3Add(piece.pos, RR_vec3Scale(RR_vec3Sub(pieces[i].place, RR_vec3Add(place, {0, 0, 0.4f})), 0.8f));
        }
        if (id.text() == "base:bike_dumoto_500" || id.text() == "base:bike_razorback_1600" || id.text() == "base:bike_police_cruiser") {
            savePicture(before, std::format("{}/pieces_{}_whole.ppm", folder, id.text().substr(5)));
            savePicture(look(), std::format("{}/pieces_{}_apart.ppm", folder, id.text().substr(5)));
        }
        std::ranges::for_each(loose, [&](ObjectId piece) { removeObject(world, piece); });
    }
    std::printf("      cut into pieces: at most %d different values in a picture\n", worst);

    Rider& rider = *world.riders.find(ride.rider().machine.racer);
    const Picture with = look();
    const std::vector<PlacedPiece> pieces = piecesOf(world, rider);
    for (std::size_t i = 0; i < pieces.size(); i++) {
        rider.hidden_pieces |= pieces[i].is_wheel ? 1u << i : 0;
    }
    const Picture without = look();
    savePicture(without, folder + "/pieces_no_wheels.ppm");
    expect(different(with, without) > 300, "a rider's bike without its wheels");
    // A loose wheel falls and lies on the ground, as large as a wheel.
    const auto wheel = std::ranges::find(pieces, true, &PlacedPiece::is_wheel);
    const ObjectId id = addObject(world, static_cast<int>(std::ranges::find(models, *modelOfBike(rider.bike)) - models.begin()), RR_vec3Add(place, {0, 0, 1}), 0);
    showOnly(world, *world.objects.find(id), 1u << (wheel - pieces.begin()));
    world.objects.find(id)->is_loose = true;
    ride.go(4);
    const MovingObject& lying = *world.objects.find(id);
    const float height = lying.pos.z - (own.pos.z - 0.5f);
    std::printf("      a loose wheel lies %.2f m above the road, %.1f m/s fast\n", static_cast<double>(height), static_cast<double>(RR_vec3Length(lying.vel)));
    expect(RR_vec3Length(lying.vel) < 0.3f && std::abs(height) < 0.8f, "it comes to rest on the road");
    savePicture(ride.look(640, 480), folder + "/pieces_loose_wheel.ppm");
}

// A police car whose blinkers a mod has switched off: the lamps on its roof stay dark too, and nothing on it moves.
void testDarkBlinkers(Drawing& drawing, const std::string& folder) {
    RaceChoices choices = choose("base:track_milk_run", 1);
    choices.computer_riders.count = 0;
    choices.vehicles_per_km = choices.people_per_km = 0;
    Hands ride(drawing, choices, folder);
    drawing.renderer->setSettings(renderSettings(ride.settings));
    ride.waitForStart();
    World& world = const_cast<World&>(ride.world());
    const Body& own = ride.rider().machine.body;
    const auto& models = world.content.things->placed_models;
    for (const ModelNumber model : {MODEL_CAR_POLICE, MODEL_AMBULANCE}) {
        const auto kind = static_cast<int>(std::ranges::find(models, baseId(model)) - models.begin());
        const Vec3f place = RR_vec3Add(own.pos, RR_vec3Scale(own.axes.x, 9));
        const ObjectId car = addObject(world, kind, place, std::atan2(own.axes.x.y, own.axes.x.x) + (model == MODEL_AMBULANCE ? 0.6f + PI : 0.6f));  // the lamps at its back flicker with the wall
        ride.go(1);
        const std::string name = model == MODEL_CAR_POLICE ? "police" : "ambulance";
        std::int64_t changes[2] = {};
        for (const bool is_off : {false, true}) {
            world.objects.find(car)->lights.set(lightBit(LightKind::BLINKER), !is_off);
            Picture last;
            for (int i = 0; i < 6; i++) {
                ride.go(0.13);
                Picture now = ride.look(960, 720);
                for (std::size_t at = 0; i > 0 && at < now.pixels.size(); at++) {
                    changes[is_off] += std::abs(now.pixels[at] - last.pixels[at]) > 40 ? 1 : 0;
                }
                savePicture(now, std::format("{}/blinkers_{}_{}_{}.ppm", folder, name, is_off ? "off" : "on", i));
                last = std::move(now);
            }
        }
        std::printf("      %s: %lld changes while it blinks, %lld when it is off\n", name.c_str(), static_cast<long long>(changes[0]), static_cast<long long>(changes[1]));
        expect(changes[0] > 500 && changes[1] * 20 < changes[0], (name + ": its lamps stay dark").c_str());
        removeObject(world, car);
    }
}

// What scripts hear about the places of lights is what the picture has.
void testLightPlaces(Drawing& drawing, const std::string& folder) {
    RaceChoices choices = choose(litTrack(drawing).c_str(), 1);
    choices.computer_riders.count = 8;
    choices.vehicles_per_km = 20;
    choices.sun_height = -24;
    Hands ride(drawing, choices, folder);
    ride.settings.has_sunlight = true;
    drawing.renderer->setSettings(renderSettings(ride.settings));
    ride.race.hands = [&](const Rider& rider, std::size_t) { return roadInput(ride.world(), rider, 0); };
    ride.waitForStart();
    ride.go(6);
    World& world = const_cast<World&>(ride.world());
    const Body& own = ride.rider().machine.body;
    // One of each kind of vehicle, among them those whose models look to the side or backwards.
    for (int i = 0; i < static_cast<int>(world.content.vehicles.size()); i++) {
        const Vec3f place = RR_vec3Add(own.pos, RR_vec3Scale(own.axes.x, 30.0f + 12.0f * static_cast<float>(i)));
        addFreeCar(world, i, {place.x, place.y, place.z + 0.5f}, static_cast<float>(i));
    }
    ride.go(0.2);
    const Vec3f middle = own.pos;
    const Frame frame = ride.screen.frame(0, 1280, 720);
    std::vector<Light> drawn;
    for (const Scene* const scene : {frame.views[0].scene, frame.views[0].only_here}) {
        if (scene != nullptr) {
            drawn.insert(drawn.end(), scene->lights.begin(), scene->lights.end());
        }
    }
    const auto compare = [&](const char* what, const std::vector<PlacedLight>& lights, float most, float range = 60) {
        int count = 0, wrong = 0;
        float farthest = 0;
        for (const PlacedLight& light : lights) {
            if (!light.is_on || light.light.kind == LightKind::BLINKER || RR_vec3Distance(light.place, middle) > range) {
                continue;
            }
            float nearest = 1000;
            const LightColor color = colorOf(light.light);
            for (const Light& one : drawn) {
                const bool is_same = std::abs(one.color.green * 255 - color.green) < 1 && std::abs(one.color.blue * 255 - color.blue) < 1 && RR_vec3Dot(one.direction, light.direction) > 0.99f;
                if (is_same) {
                    nearest = std::min(nearest, RR_vec3Distance({static_cast<float>(one.position.x), static_cast<float>(one.position.y), static_cast<float>(one.position.z)}, light.place));
                }
            }
            count++;
            wrong += nearest > most ? 1 : 0;
            farthest = std::max(farthest, nearest);
        }
        std::printf("      %s: %d lights near, at most %.3f m beside those in the picture\n", what, count, static_cast<double>(farthest));
        expect(count > 0 && wrong == 0, (std::string(what) + ": scripts know where the lights are").c_str());
    };
    std::vector<PlacedLight> bikes, cars, lamps;
    const auto add = [](std::vector<PlacedLight>& to, const std::vector<PlacedLight>& more) { to.insert(to.end(), more.begin(), more.end()); };
    for (const auto [id, rider] : world.riders) {
        add(bikes, lightsOf(world, rider));
    }
    for (const auto [id, vehicle] : world.vehicles) {
        add(cars, lightsOf(world, vehicle));
    }
    for (std::uint32_t i = 0; i < world.content.things->standing.size(); i++) {
        add(lamps, lightsOf(world, i, roadThing(world, i)));
    }
    constexpr float A_STEP = 2.5f;  // metres: the picture is up to one behind
    compare("bikes", bikes, A_STEP);
    compare("vehicles", cars, A_STEP, 600);
    compare("street lamps", lamps, 0.02f);
}

// At night: a car with its lights among dark ones, a lamp that is off among the others, and the own bike's
// before and after its button, by keyboard and gamepad.
void testSingleLights(Drawing& drawing, const std::string& folder) {
    const std::string track_id = litTrack(drawing);
    RaceChoices choices = choose(track_id.c_str(), 1);
    choices.computer_riders.count = 0;
    choices.sun_height = -24;
    std::optional<FakeGamepad> pad(std::in_place);
    Hands ride(drawing, choices, folder);
    ride.settings.has_sunlight = ride.settings.has_shadows = true;
    drawing.renderer->setSettings(renderSettings(ride.settings));
    ride.waitForStart();
    const auto look = [&](const char* name) { savePicture(ride.look(1280, 720), std::format("{}/single_{}.ppm", folder, name)); };
    World& world = const_cast<World&>(ride.world());

    world.road_lights = {false, false, false};
    ride.race.edit([&](World& raced, const WorldMap&) { raced.riders.find(ride.race.ownRiders()[0])->has_lights = false; });
    look("bike_off");
    ride.key(SDL_SCANCODE_H, true);
    ride.go(1);
    expect(ride.rider().has_lights, "the button on the keyboard switches the own bike's lights, once while it is held");
    look("bike_key");
    ride.key(SDL_SCANCODE_H, false);
    ride.go(3);
    look("bike_on");
    ride.button(pad->id, SDL_GAMEPAD_BUTTON_LEFT_STICK, true);
    ride.go(0.2);
    ride.button(pad->id, SDL_GAMEPAD_BUTTON_LEFT_STICK, false);
    ride.go(0.2);
    expect(!ride.rider().has_lights, "pressing the gamepad's stick switches them back");
    look("bike_pad");

    const Body& bike = ride.rider().machine.body;
    std::vector<VehicleId> cars;
    for (int i = 0; i < 3; i++) {
        const Vec3f place = RR_vec3Add(bike.pos, RR_vec3Add(RR_vec3Scale(bike.axes.x, 14), RR_vec3Scale(bike.axes.y, 5.0f * static_cast<float>(1 - i))));
        cars.push_back(addFreeCar(world, 0, {place.x, place.y, place.z + 0.5f}, std::atan2(bike.axes.x.y, bike.axes.x.x) + PI));
    }
    ride.go(3);
    world.vehicles.find(cars[1])->lights.set(ALL_LAMPS, true);
    ride.go(0.1);
    look("car");
    world.road_lights.vehicles = true;
    world.vehicles.find(cars[1])->lights.set(ALL_LAMPS, false);
    ride.go(0.1);
    look("car_off");
    for (const VehicleId car : cars) {
        world.vehicles.remove(car);
    }

    // On the way there is a place with several street lamps ahead. The nearest one goes out.
    world.road_lights.street_lamps = true;
    ride.race.hands = [&](const Rider& rider, std::size_t) { return roadInput(ride.world(), rider, 0); };
    std::uint32_t lamp = 0;
    int lamps_ahead = 0;
    for (int i = 0; i < 900 && lamps_ahead < 2; i++) {
        ride.go(0.1);
        lamps_ahead = 0;
        float nearest = 140;  // metres
        std::uint32_t number = 0;
        for (const StandingThing& thing : world.content.things->standing) {
            const Vec3f way = RR_vec3Sub(thing.position, bike.pos);
            const float metres = RR_vec3Length(way);
            if (thing.model.text().find("street_lamp") != std::string::npos && RR_vec3Dot(way, bike.axes.x) > 0.95f * metres && metres > 20 && metres < 140) {
                lamps_ahead++;
                lamp = metres < nearest ? number : lamp;
                nearest = std::min(nearest, metres);
            }
            number++;
        }
    }
    expect(lamps_ahead >= 2, "street lamps stand together");
    look("lamps");
    world.signals.setAt(lamp, ALL_LAMPS, false);
    ride.go(0.05);
    look("lamp_off");

    // In a thunderstorm: just before a lightning and right in it.
    world.sky.weather.lightning = 1;
    world.road_lights.street_lamps = world.road_lights.vehicles = world.road_lights.windows = true;
    world.riders.find(ride.race.ownRiders()[0])->has_lights = true;
    const auto strike = [&] { return strikeAt(world.step * static_cast<double>(world.rules.stepSeconds()), 1); };
    ride.go(4);
    const auto brightness = [](const Picture& picture) { return std::accumulate(picture.pixels.begin(), picture.pixels.end(), 0.0) / static_cast<double>(picture.pixels.size()); };
    Picture dark = ride.look(1280, 720);
    for (int i = 0; i < 3000 && !(strike() && strike()->age < 0.06f && strike()->metres < 900); i++) {
        if (!strike() && i % 25 == 0) {
            dark = ride.look(1280, 720);
        }
        ride.go(0.04);
    }
    ride.go(0.04);  // what is seen is up to a step behind
    const Picture flash = ride.look(1280, 720);
    savePicture(dark, folder + "/single_storm_dark.ppm");
    savePicture(flash, folder + "/single_storm_flash.ppm");
    std::printf("      brightness %.0f, in the lightning %.0f\n", brightness(dark), brightness(flash));
    expect(brightness(flash) > brightness(dark) * 1.1, "a lightning lights the road up");

    pad.reset();  // else the second player rides with it, and the first one has all keys
    choices.player_count = 2;
    Hands both(drawing, choices, folder);
    both.waitForStart();
    both.key(SDL_SCANCODE_U, true);
    both.go(0.2);
    both.key(SDL_SCANCODE_U, false);
    const auto hasLights = [&](std::size_t player) { return both.world().riders.find(both.race.ownRiders()[player])->has_lights; };
    expect(!hasLights(1) && hasLights(0), "in a split screen each has his own button");
    savePicture(both.look(1280, 720), folder + "/single_split.ppm");
}

// Rides along the road by itself, through the network inside this PC.
class OnlineRide : public NetRace {
public:
    using NetRace::NetRace;
    void step(std::span<const RiderInput> inputs, std::vector<RideEvent>& events) override {
        wanted = inputs[0];
        const Rider* const rider = world().riders.find(ownRiders()[0]);
        const RiderInput input = rider != nullptr ? roadInput(world(), *rider, static_cast<float>(ownRiders()[0].index) * 3) : RiderInput{};
        NetRace::step({&input, 1}, events);
        steps++;
    }
    int steps = 0;
    RiderInput wanted;  // what the player's own hands did
};

// How many of the ROM's sounds are to be heard, without the music.
int playingSounds(GameSound& sound) { return sound.mixer().playingCount() - (sound.mixer().isPlaying(sound.music().handle) ? 1 : 0); }  // a song may just have ended

// A host and somebody who has joined, each with his window, until both see the results. In real time.
void testOnline(Drawing& drawing, const std::string& folder) {
    const FakeGamepad pad;
    RaceChoices choices[] = {choose("base:track_pit_of_despair", 1, GameMode::ONE_LAP), choose("base:track_milk_run")};
    Settings settings = Hands::startSettings();
    const auto data = [&] { return GameData{drawing.assets.world, drawing.assets.tracks, raceContent(drawing.assets), fs::path(folder) / "no_mods_here"}; };
    std::string problem;
    std::unique_ptr<OnlineGame> games[2];
    // Another of these tests may run on this PC.
    int port = 18765;
    for (; !games[0] && port < 18775; port++) {
        problem.clear();
        games[0] = OnlineGame::host(data(), choices[0], settings.bugs, {port, false}, problem);
    }
    games[1] = OnlineGame::join(data(), choices[1], "127.0.0.1:" + std::to_string(port - 1), problem);
    expect(games[0] && games[1], ("a game is hosted and joined on this PC " + problem).c_str());
    const auto waitFor = [&](const auto& is_done) {
        for (int i = 0; i < 2000 && !is_done(); i++) {
            for (const auto& game : games) {
                game->update(SDL_GetTicksNS());
            }
            reportAlive();
            SDL_Delay(5);
        }
        return is_done();
    };
    expect(waitFor([&] { return games[0]->client().players().size() == 2 && games[1]->client().players().size() == 2; }), "both are in the lobby");
    games[0]->startRace(choices[0], settings.bugs);
    expect(waitFor([&] { return games[0]->wantsRace() && games[1]->wantsRace(); }), "the race begins for both");

    SoundWatch heard(silentSound());  // by both
    std::optional<OnlineRide> rides[2];
    std::optional<GameUi> uis[2];
    std::unique_ptr<RaceScreen> screens[2];
    for (int i = 0; i < 2; i++) {
        rides[i].emplace(*games[i]);
        uis[i].emplace(settings).setOnlineGame([&games, i] { return games[i].get(); });
        screens[i] = std::make_unique<RaceScreen>(drawing, *rides[i], withLauncher(uis[i].value(), settings), settings, folder + "/settings.txt", choices[i], nullptr, silentSound());
    }
    const auto draw = [&] {
        reportAlive();
        SDL_PumpEvents();
        for (const auto& screen : screens) {
            screen->draw(SDL_GetTicksNS());
        }
    };
    const auto go = [&](double seconds) {
        for (const Uint64 end = SDL_GetTicksNS() + static_cast<Uint64>(seconds * 1e9); SDL_GetTicksNS() < end;) {
            draw();
        }
    };
    const auto tap = [&](int player, SDL_Scancode code) {
        for (const bool down : {true, false}) {
            SDL_Event event = keyEvent(code, down, SDL_GetTicksNS());
            event.key.key = SDL_GetKeyFromScancode(code, SDL_KMOD_NONE, false);
            event.key.windowID = SDL_GetWindowID(screens[player]->windows()[0]->window());
            screens[player]->handleEvent(event);
        }
    };
    go(8);
    expect(games[1]->say("See you at the finish") && games[0]->lobby().is_race_on, "somebody writes during the race");
    go(1);
    const auto& chat = games[0]->lobby().chat;
    expect(chat.size() == 1 && chat[0].player == games[1]->lobby().players[1].number && games[1]->lobby().chat.size() == 1, "and both get it there");
    expect(heard.countOwn(SOUND_ENGINE_0_START) == 2 && heard.count(SOUND_ENGINE_0_RUN) >= 2 && playingSounds(silentSound()) > 0, "each hears their own engine start and run");

    // As the debug panel does it.
    expect(rides[0]->canEdit() && !rides[1]->canEdit(), "only the host may change the race");
    const auto rain = [](World& world, const WorldMap&) { world.sky.weather.rain = 1; };
    rides[1]->edit(rain);
    go(0.5);
    expect(rides[0]->world().sky.weather.rain == 0, "nobody else can");
    rides[0]->edit([rain](World& world, const WorldMap& map) {
        rain(world, map);
        world.rules.handling = Handling::QUICK;
        addComputerRacer(world);
    });
    go(1);
    for (const auto& ride : rides) {
        const World& world = ride->world();
        expect(world.sky.weather.rain == 1 && world.rules.handling == Handling::QUICK && world.riders.size() == 3, "both see what the host has changed");
    }
    rides[0]->edit([](World& world, const WorldMap&) {
        world.sky.weather = {};
        world.rules.handling = Handling::ORIGINAL;
        world.riders.remove(world.riders.idAt(2));
    });
    go(1);
    expect(rides[1]->world().riders.size() == 2, "and what goes away again");

    const auto savePictureOf = [&](int player, const std::string& name) {
        for (const Size& size : PICTURE_SIZES) {
            const ImageId image = drawing.renderer->addImage(size.width, size.height);
            Frame frame = screens[player]->frame(0, size.width, size.height);
            frame.window = {};
            frame.image = image;
            expect(drawing.renderer->draw({&frame, 1}) == DrawResult::DRAWN, name.c_str());
            savePicture(drawing.renderer->readImage(image), std::format("{}/{}_{}x{}.ppm", folder, name, size.width, size.height));
            drawing.renderer->remove(image);
        }
    };

    // By keys: T, some letters, which must not steer, and Enter.
    const auto type = [&](const char* text) {
        SDL_Event event = {};
        event.type = SDL_EVENT_TEXT_INPUT;
        event.text.windowID = SDL_GetWindowID(screens[1]->windows()[0]->window());
        event.text.text = text;
        screens[1]->handleEvent(event);
    };
    const int steps_before = rides[1]->steps;
    tap(1, SDL_SCANCODE_T);
    expect(screens[1]->menu() != nullptr && screens[1]->menu()->rows().size() == 1, "T opens a line to type in");
    type("Behind you");
    screens[1]->handleEvent(keyEvent(SDL_SCANCODE_W, true, SDL_GetTicksNS()));
    screens[1]->handleEvent(keyEvent(SDL_SCANCODE_A, true, SDL_GetTicksNS()));
    go(0.5);
    expect(rides[1]->steps > steps_before && rides[1]->wanted.throttle == 0 && rides[1]->wanted.steer == 0, "keys don't steer meanwhile, and the race goes on");
    savePictureOf(1, "online_typing");
    // Unlike a gamepad, with which one can ride and write.
    screens[1]->handleEvent(buttonEvent(pad.id, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, true, SDL_GetTicksNS()));
    go(0.3);
    expect(rides[1]->wanted.buttons == RideButtons{RideButton::TAUNT} && screens[1]->menu() != nullptr, "but a gamepad's buttons still count for the ride");
    screens[1]->handleEvent(buttonEvent(pad.id, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, false, SDL_GetTicksNS()));
    screens[1]->handleEvent(keyEvent(SDL_SCANCODE_W, false, SDL_GetTicksNS()));
    screens[1]->handleEvent(keyEvent(SDL_SCANCODE_A, false, SDL_GetTicksNS()));
    tap(1, SDL_SCANCODE_RETURN);
    expect(screens[1]->menu() == nullptr, "Enter sends it");
    screens[1]->handleEvent(keyEvent(SDL_SCANCODE_W, true, SDL_GetTicksNS()));
    go(0.3);
    expect(rides[1]->wanted.throttle == 255, "and the keys ride again");
    screens[1]->handleEvent(keyEvent(SDL_SCANCODE_W, false, SDL_GetTicksNS()));
    go(1);
    expect(games[0]->lobby().chat.size() == 2 && games[0]->lobby().chat[1].text == "Behind you", "and the host gets it");
    savePictureOf(0, "online_chat");
    tap(1, SDL_SCANCODE_T);
    type("nothing");
    tap(1, SDL_SCANCODE_ESCAPE);
    go(0.5);
    expect(screens[1]->menu() == nullptr && games[0]->lobby().chat.size() == 2, "Escape sends nothing");

    tap(1, SDL_SCANCODE_ESCAPE);
    {
        RaceMenu* const menu = screens[1]->menu();
        const int talk = findRow(menu->rows(), langText("race.talk"));
        expect(talk > 0, "the menu has the players and the chat");
        menu->rows()[static_cast<std::size_t>(talk)].change(1);
        expect(findRow(menu->rows(), games[0]->lobby().players[0].name) > 0, "everybody is there");
        savePictureOf(1, "online_talk");
        tap(1, SDL_SCANCODE_ESCAPE);
    }
    const int steps = rides[1]->steps;
    go(1);
    expect(screens[1]->menu() != nullptr && rides[1]->steps > steps + 15, "the race goes on behind the menu");
    tap(1, SDL_SCANCODE_ESCAPE);
    const std::uint32_t number = rides[0]->raceNumber();
    heard.played.clear();
    rides[0]->restart();
    go(2);
    const auto printState = [&] {
        for (int i = 0; i < 2; i++) {
            const World& world = rides[i]->world();
            const ClientStats& stats = games[i]->client().race().stats();
            std::printf("      window %d: race %u (%u before), phase %d, step %u, clock %.1f, %u steps confirmed, %u whole Worlds, %u disagreements\n", i, rides[i]->raceNumber(), number,
                        static_cast<int>(world.race.phase), world.step, static_cast<double>(world.race.clock), static_cast<unsigned>(stats.steps_confirmed),
                        static_cast<unsigned>(stats.whole_worlds), static_cast<unsigned>(stats.disagreements));
            for (const auto [id, rider] : world.riders) {
                const Vec3f& pos = rider.machine.body.pos;
                std::printf("        rider %u at %.1f %.1f %.1f, %.1f m/s, node %d, %.0f m ridden, tumbling %d, finished %d\n", id.index, static_cast<double>(pos.x), static_cast<double>(pos.y), static_cast<double>(pos.z),
                            static_cast<double>(rider.machine.body.speed), rider.info.node, static_cast<double>(rider.machine.odometer), rider.machine.tumbling, rider.info.finished);
            }
        }
    };
    if (rides[1]->raceNumber() == number || rides[1]->world().race.phase != RacePhase::COUNTDOWN) {
        printState();
    }
    expect(rides[1]->raceNumber() != number && rides[1]->world().race.phase == RacePhase::COUNTDOWN, "the host begins anew, for both");
    expect(heard.countOwn(SOUND_ENGINE_0_START) == 2, "with the engines started again");

    float farthest = 0;  // between what both show for the same rider at the same step
    std::map<std::uint32_t, Vec3f> places;
    for (const Uint64 end = SDL_GetTicksNS() + 240 * SDL_NS_PER_SECOND; SDL_GetTicksNS() < end && !(screens[0]->isRaceOver() && screens[1]->isRaceOver());) {
        draw();
        const RiderId shown = rides[0]->ownRiders()[0];
        for (int i = 0; i < 2; i++) {
            const World& world = rides[i]->world();
            const Rider* const rider = world.riders.find(shown);
            const auto [known, is_new] = places.try_emplace(world.step, rider->machine.body.pos);
            if (!is_new) {
                farthest = std::max(farthest, RR_vec3Distance(known->second, rider->machine.body.pos));
            }
        }
    }
    if (!screens[0]->isRaceOver() || !screens[1]->isRaceOver()) {
        printState();
    }
    expect(screens[0]->isRaceOver() && screens[1]->isRaceOver(), "both see the results");
    for (int i = 0; i < 2; i++) {
        const World& world = rides[i]->world();
        std::printf("      window %d: %s and %s, at most %.2f m between both pictures of a rider\n", i, raceTimeText(world.riders.find(rides[0]->ownRiders()[0])->info.race_time).c_str(),
                    raceTimeText(world.riders.find(rides[1]->ownRiders()[0])->info.race_time).c_str(), static_cast<double>(farthest));
    }
    expect(rides[0]->world().riders.find(rides[1]->ownRiders()[0])->info.race_time == rides[1]->world().riders.find(rides[1]->ownRiders()[0])->info.race_time, "with the same times");
    go(1.5);
    savePictureOf(1, "online_end");
    tap(0, SDL_SCANCODE_RETURN);
    tap(1, SDL_SCANCODE_RETURN);
    expect(screens[0]->isDone() && screens[1]->isDone(), "and both go to the pages after a race");
    games[0]->leaveRace();
    games[1]->leaveRace();
    go(1);
    screens[0].reset();
    rides[0].reset();
    games[0].reset();
    for (int i = 0; i < 100 && !games[1]->isOver(); i++) {
        games[1]->update(SDL_GetTicksNS());
        SDL_Delay(10);
    }
    expect(games[1]->isOver() && !games[1]->endText().empty(), ("until the host is gone: " + games[1]->endText()).c_str());
    screens[1].reset();
    expect(playingSounds(silentSound()) == 0, "nothing of the race is heard any more");
}

// --- What riders wear ---

fs::path modsWithAttachments(const std::string& folder) {
    const fs::path place = fs::path(folder) / "mods_attachments";
    fs::remove_all(place);
    fs::create_directories(place / "mods");
    fs::copy(fs::path(PORT_FOLDER) / "mods/base", place / "mods/base", fs::copy_options::recursive);
    attachments_mod::write(place / "mods");
    return place;
}

// One rider from four sides. The race's own camera decides how detailed he is.
void saveSheet(Drawing& drawing, RaceShow& show, const World& world, const RaceLook& look, const std::string& file) {
    constexpr int WIDTH = 1600, HEIGHT = 1200;
    std::vector<RaceView> views(1, RaceView((*world.riders.begin()).id));
    const Ground ground = {drawing.assets.world, world.content.ride_tuning.surfaces};
    views[0].step(show, 1, ground, look.bugs, world.rules.stepSeconds());
    show.draw(1, 1.0f / 30, look, views);
    const RiderSight& sight = show.riders[0].now;
    const Vec3f middle = RR_vec3Lerp(sight.rider_place, RR_vec3Add(sight.bike_place, {0, 0, 0.6f}), 0.4f);
    const float distance = RR_vec3Distance(sight.rider_place, sight.bike_place) + 2.4f;
    Scene around;
    around.background.horizon = around.background.above = {0.55f, 0.6f, 0.65f, 1};
    around.fog.is_on = false;
    Frame frame;
    constexpr float ANGLES[] = {180, 135, 60, -90};  // behind, behind to the left, before to the left, to the right
    for (int i = 0; i < 4; i++) {
        View& view = frame.views.emplace_back(views[0].toView(around));
        const float angle = sight.bike_euler.z + ANGLES[i] * PI / 180;
        const Vec3f eye = RR_vec3Add(middle, {std::cos(angle) * distance, std::sin(angle) * distance, 0.5f});
        view.camera.eye = {eye.x, eye.y, eye.z};
        view.camera.up = {0, 0, 1};
        view.camera.near_limit = 0.2f;
        lookAt(view.camera, {middle.x, middle.y, middle.z});
        view.left = i % 2 == 0 ? 0 : 0.5f;
        view.top = i < 2 ? 0 : 0.5f;
        view.right = view.left + 0.5f;
        view.bottom = view.top + 0.5f;
    }
    frame.image = drawing.renderer->addImage(WIDTH, HEIGHT);
    expect(drawing.renderer->draw({&frame, 1}) == DrawResult::DRAWN, "a picture is drawn");
    savePicture(drawing.renderer->readImage(frame.image), file);
    drawing.renderer->remove(frame.image);
}

// Mods' models and animations in the place of the game's, and new movements for riders. A folder "replacing" beside the pictures
// can have a mod.json and files to look at instead.
void testReplacing(Drawing& drawing, const std::string& folder) {
    Mod mod;
    mod.info = {.id = "test_mod"};
    std::vector<std::string> problems;
    if (const fs::path own = fs::path(folder) / "replacing"; fs::exists(own)) {
        for (Mod& read : readMods(own, problems)) {
            mod = std::move(read);
        }
        expect(problems.empty(), problems.empty() ? "reads the mod" : problems.front().c_str());
    } else {
        std::vector<TestNode> arms;
        for (const std::string_view name : RIDER_BONE_NAMES) {
            arms.push_back({std::string(name), arms.empty() ? -1 : 0, {}, 0.3f});
        }
        mod.files = {{"models/model_bike.glb", movingGlb({{"body", -1, {}, 1.5f}, {"rear_wheel", 0, {0, 0.3f, -0.7f}, 0.3f}, {"front_wheel", 0, {0, 0.3f, 0.7f}, 0.3f}}, "")},
                     {"models/model_rider.glb", movingGlb(arms, "", "skin_torso")},
                     {"models/model_taxi.glb", movingGlb({{"body", -1, {}, 3}, {"flag", 0, {0, 3, 0}, 1}}, "flag")},
                     {"anims/anim_fist.glb", movingGlb(arms, "right_upper_arm")},
                     {"main.lua", "content.addAnimation('test_mod:fist', { animation = 'test_mod:anim_fist' })\n"
                                  "events.onStep(function() for _, r in ipairs(race.riders()) do if not r.animation() then r.playAnimation('test_mod:fist') end end end)"}};
        mod.replaces = {{"base:model_rider_sport_man", "test_mod:model_rider"}, {"base:model_car_taxi", "test_mod:model_taxi"}, {"base:anim_rider_sport_wheelie", "test_mod:anim_fist"}};
        for (const auto& entry : drawing.assets.bike_tunings) {
            mod.replaces.emplace(bikeModel(entry.id).text(), "test_mod:model_bike");
        }
    }
    const std::vector<Mod> mods = {mod};
    const auto ride = [&](std::span<const Mod> with, const char* name) {
        useReplacements(drawing, with);
        RaceChoices choices = choose("base:track_milk_run");
        choices.computer_riders.count = 6;
        choices.vehicles_per_km = 20;
        Hands hands(drawing, choices, folder, 60, {}, {}, nullptr, with);
        hands.race.hands = [&](const Rider& rider, std::size_t) { return roadInput(hands.world(), rider, 0); };
        for (int i = 0; i < 2; i++) {  // while everybody waits, only what moves by itself moves
            hands.go(0.2);
            savePicture(hands.look(1280, 720), std::format("{}/replacing_{}_grid_{}.ppm", folder, name, i));
        }
        hands.waitForStart();
        hands.go(6);
        Picture picture = hands.look(1280, 720);
        savePicture(picture, std::format("{}/replacing_{}.ppm", folder, name));
        bool moves = false;
        for (int i = 0; i < 3; i++) {
            hands.go(0.25);
            savePicture(hands.look(1280, 720), std::format("{}/replacing_{}_{}.ppm", folder, name, i));
            moves |= !hands.rider().gesture.kind.empty();
        }
        expect(hands.race.problem().empty(), hands.race.problem().empty() ? "the mod loads" : hands.race.problem().c_str());
        expect(moves == !with.empty(), "he makes the mod's movement if there is one");
        std::printf("      %s: %d steps, at %.2f\n", name, static_cast<int>(hands.world().step), hands.rider().machine.body.pos.x);
        return std::pair{std::move(picture), hands.rider().machine.body.pos};
    };
    const auto before = ride({}, "before");
    const auto with = ride(mods, "with");
    const auto after = ride({}, "after");
    expect(before.first.pixels != with.first.pixels, "they are seen");
    expect(before.first.pixels == after.first.pixels, "without the mod everything is as before");
    expect(RR_vec3Distance(before.second, with.second) == 0, "and he rides the same way with it");
    expect(drawing.renderer->stats().validation_messages == 0, "Vulkan has nothing to say");
}

// A race that was really ridden, watched again, with everything that one can do meanwhile.
// A .wav of so many seconds with one note.
std::string noteFile(float hertz, float seconds, int channels = 1) {
    constexpr int RATE = 22050;
    const auto count = static_cast<std::uint32_t>(seconds * RATE) * static_cast<std::uint32_t>(channels);
    std::string file = "RIFF";
    const auto put = [&file](std::uint32_t value, int bytes) {
        for (int i = 0; i < bytes; i++) {
            file += static_cast<char>(value >> (8 * i));
        }
    };
    put(36 + count * 2, 4);
    file += "WAVEfmt ";
    put(16, 4);
    put(1, 2);
    put(static_cast<std::uint32_t>(channels), 2);
    put(RATE, 4);
    put(static_cast<std::uint32_t>(RATE * channels * 2), 4);
    put(static_cast<std::uint32_t>(channels * 2), 2);
    put(16, 2);
    file += "data";
    put(count * 2, 4);
    for (std::uint32_t i = 0; i < count; i++) {
        put(static_cast<std::uint32_t>(static_cast<std::int32_t>(20000 * std::sin(2 * std::numbers::pi * hertz * (i / static_cast<std::uint32_t>(channels)) / RATE))) & 0xFFFF, 2);
    }
    return file;
}

// How loud one note is in one channel.
double noteIn(const std::vector<float>& samples, int channels, int channel, double hertz) {
    double real = 0, imaginary = 0;
    const std::size_t frames = samples.size() / static_cast<std::size_t>(channels);
    for (std::size_t i = 0; i < frames; i++) {
        const double angle = 2 * std::numbers::pi * hertz * static_cast<double>(i) / Mixer::RATE, sample = samples[i * static_cast<std::size_t>(channels) + static_cast<std::size_t>(channel)];
        real += sample * std::cos(angle);
        imaginary += sample * std::sin(angle);
    }
    return frames > 0 ? 2 * std::hypot(real, imaginary) / static_cast<double>(frames) : 0;
}

// What a mod wants to be heard and seen: a siren on another rider that comes from where he is, a song, and fire on the player's bike;
// the same again in the replay.
void testModSounds(Drawing& drawing, const std::string& folder, const std::string& rom_path) {
    {
        // What each name plays: a file beside others of its name, and the same one for several names.
        Mod all, look;
        all.info = {.id = "all"};
        all.files = {{"sounds/sound_a.wav", noteFile(500, 0.1f)}, {"sounds/sound_a.md", "its licence"}, {"songs/song_a.wav", noteFile(500, 0.1f)}};
        all.replaces = {{"base:sound_cow_1", "all:sound_a"}, {"base:song_3", "all:song_a"}};
        all.sound_groups = {{"all:own", {{"all:sound_a"}}}};
        look = all;
        look.info.id = "look";
        look.info.kind = ModKind::VISUAL;
        look.replaces.clear();
        look.sound_groups = {{"all:own", {{"base:sound_cow_1"}}}};
        const ModSounds read(std::vector{all, look}), other(std::vector{look});
        const std::map<TextId, Sound> sounds = read.readSounds();
        const auto cow = sounds.find(*TextId::parse("base:sound_cow_1")), own = sounds.find(*TextId::parse("all:sound_a"));
        expect(cow != sounds.end() && own != sounds.end() && cow->second.recording == own->second.recording, "one file is read once for all its names");
        expect(!read.hasSameSong(other, *TextId::parse("base:song_3")) && read.hasSameSong(read, *TextId::parse("base:song_3")) && read.hasSameSong(other, *TextId::parse("base:song_1")), "which songs are others");
        const TextId group = *TextId::parse("all:own");
        expect(read.added().groups.at(group).size() == 2 && read.addedForAll().groups.at(group).size() == 1, "what only this player has isn't part of what everybody hears");
        read.giveUp();
        expect(read.readSounds().empty() && !read.readSong(*TextId::parse("all:song_a")), "reading can be stopped");
    }
    constexpr double SIREN = 3000, SONG = 5000;
    constexpr int CHANNELS = 8;
    constexpr double ANGLES[CHANNELS] = {330, 30, 0, 0, 210, 150, 270, 90};  // clockwise from the front, see speakers.cpp
    Mod mod;
    mod.info = {.id = "test_mod"};
    mod.files = {{"sounds/sound_siren.wav", noteFile(SIREN, 0.5f)}, {"songs/song_a.wav", noteFile(SONG, 3, 2)},
                 {"effects/effect_fire.json", R"({ "per_second": 100, "life": 1, "speed": [1, 2], "spread": 20, "size": 0.6, "end_size": 0.1, "color": "#ffd040", "end_color": "#ff2000", "ignore_lighting": true })"},
                 {"main.lua", "events.onRaceStart(function() local own, other for _, r in ipairs(race.riders()) do if r.control() == RiderControl.PLAYER then own = r else other = other or r end end\n"
                              "sound.play('test_mod:sound_siren', { rider = other, loop = true, range = 1000 }) music.play('test_mod:song_a')\n"
                              "effects.play('test_mod:effect_fire', { rider = own, loop = true, position = { x = -1 } }) end)"}};
    const std::vector<Mod> mods = {mod};
    RaceChoices choices = choose("base:track_milk_run");
    choices.computer_riders.count = 1;
    GameSound& sound = silentSound();
    sound.load(rom_path);
    std::vector<float> samples;
    int right = 0, moments = 0, places = 0;
    const auto listen = [&](Hands& hands, const World& world, RiderId own_id) {
        sound.mixer().setSpeakers(SpeakerSetup::SURROUND_7_1);
        samples.clear();
        sound.recording = &samples;
        hands.go(0.1);
        sound.recording = nullptr;
        RiderId other_id;
        for (const auto [id, rider] : world.riders) {
            other_id = id != own_id ? id : other_id;
        }
        const Vec3f away = RR_vec3Sub(world.riders.find(other_id)->machine.draw_pos, world.riders.find(own_id)->machine.draw_pos);
        const Camera camera = hands.screen.frame(0).views[0].camera;
        const double heading = std::atan2(camera.forward.y, camera.forward.x), bearing = std::atan2(away.y, away.x);
        const double wanted = std::fmod((heading - bearing) * 180 / std::numbers::pi + 720, 360);
        std::array<double, CHANNELS> loud{};
        for (int channel = 0; channel < CHANNELS; channel++) {
            loud[static_cast<std::size_t>(channel)] = noteIn(samples, CHANNELS, channel, SIREN);
        }
        const auto loudest = static_cast<std::size_t>(std::ranges::max_element(loud) - loud.begin());
        const double off = std::abs(std::remainder(ANGLES[loudest] - wanted, 360));
        std::printf("      at %.0f degrees, %.0f m away: loudest at %.0f degrees, %.4f; song %.4f and %.4f behind\n", wanted, RR_vec3Length(away), ANGLES[loudest], loud[loudest],
                    noteIn(samples, CHANNELS, 0, SONG), noteIn(samples, CHANNELS, 4, SONG));
        moments++;
        right += off < 40 && loud[loudest] > 0.002 ? 1 : 0;
        places |= 1 << loudest;
    };
    std::shared_ptr<const Replay> replay;
    {
        Hands ride(drawing, choices, folder, 60, {}, {}, nullptr, mods);
        sound.waitUntilLoaded();
        ride.go(1);
        const RiderId own = ride.race.ownRiders()[0];
        for (int i = 0; i < 12; i++) {
            // Around the player, a little further each time.
            ride.race.edit([&](World& world, const WorldMap&) {
                const double angle = i * std::numbers::pi / 6;
                for (auto [id, rider] : world.riders) {
                    if (id != own) {
                        rider.machine.body.pos = rider.machine.draw_pos =
                            RR_vec3Add(world.riders.find(own)->machine.body.pos, {static_cast<float>(12 * std::cos(angle)), static_cast<float>(12 * std::sin(angle)), 0});
                    }
                }
            });
            ride.go(0.1);
            listen(ride, ride.world(), own);
        }
        expect(right == moments && std::popcount(static_cast<unsigned>(places)) >= 5, std::format("the siren comes from where its rider is: {} of {} times", right, moments).c_str());
        ride.waitForStart();
        ride.go(2);
        listen(ride, ride.world(), own);
        expect(noteIn(samples, CHANNELS, 0, SONG) > 0.01 && noteIn(samples, CHANNELS, 4, SONG) < 0.001, "the mod's song plays, in front");
        savePicture(ride.look(1280, 720), folder + "/mod_sounds_fire.ppm");
        ride.tap(SDL_SCANCODE_ESCAPE);
        ride.go(0.3);
        listen(ride, ride.world(), own);
        expect(noteIn(samples, CHANNELS, 0, SIREN) + noteIn(samples, CHANNELS, 4, SIREN) < 0.0005, "a pause is silent");
        ride.tap(SDL_SCANCODE_ESCAPE);
        ride.go(0.5);
        listen(ride, ride.world(), own);
        expect(std::ranges::max(samples) > 0.01f && ride.race.problem().empty(), ("and it goes on after it " + ride.race.problem()).c_str());
        replay = std::make_shared<const Replay>(*ride.race.takeReplay());
    }
    expect(playingSounds(sound) <= 1, "nothing but the music plays after the race");
    std::string problem;
    const std::unique_ptr<ReplayRace> race = ReplayRace::open(drawing.assets, replay, ReplayPart::WHOLE_RACE, {}, problem);
    expect(race != nullptr, ("the replay can be watched " + problem).c_str());
    if (race) {
        Hands watcher(drawing, choices, folder, 60, {}, {}, race.get());
        sound.waitUntilLoaded();
        watcher.go(1);
        samples.clear();
        sound.recording = &samples;
        watcher.go(0.5);
        sound.recording = nullptr;
        double all = 0;
        for (int channel = 0; channel < CHANNELS; channel++) {
            all += noteIn(samples, CHANNELS, channel, SIREN);
        }
        expect(all > 0.005, "the siren is in the replay");
        savePicture(watcher.look(1280, 720), folder + "/mod_sounds_replay.ppm");
    }
    sound.mixer().setSpeakers(SpeakerSetup::STEREO);
}

void testReplay(Drawing& drawing, const std::string& folder) {
    RaceChoices choices = choose("base:track_milk_run");
    choices.computer_riders.count = 8;
    choices.vehicles_per_km = 40.0f;
    choices.police = PoliceChoice{.most_riders = 2};
    std::shared_ptr<const Replay> replay;
    std::vector<Vec3f> places;  // of the player, after each step
    {
        Hands ride(drawing, choices, folder);
        ride.waitForStart();
        ride.key(SDL_SCANCODE_UP, true);
        for (int i = 0; i < 25; i++) {
            ride.go(1);
            if (i == 10) {
                ride.race.edit([](World& world, const WorldMap&) { world.sky.weather.rain = 1; });
            }
            if (i == 12) {
                ride.race.edit([&](World& world, const WorldMap&) {  // the longest truck across his way, for a crash
                    const std::vector<VehicleModel>& models = world.content.vehicles;
                    const auto longest = std::ranges::max_element(models, {}, &VehicleModel::length) - models.begin();
                    const Body& bike = world.riders.find(ride.race.ownRiders()[0])->machine.body;
                    addFreeCar(world, static_cast<int>(longest), RR_vec3Add(bike.pos, RR_vec3Scale(bike.axes.x, 30)), bike.euler.z + PI / 2);
                });
            }
            ride.key(SDL_SCANCODE_RIGHT, i >= 14 && i % 4 < 2);  // off the road
        }
        ride.key(SDL_SCANCODE_RIGHT, false);
        ride.key(SDL_SCANCODE_UP, false);
        ride.go(0.1);
        places.push_back(ride.world().riders.find(ride.race.ownRiders()[0])->machine.draw_pos);
        const std::uint32_t steps = ride.world().step;
        std::optional<Replay> taken = ride.race.takeReplay();
        expect(taken && taken->steps.size() == steps && !ride.race.takeReplay(), std::format("a race of {} steps is kept", steps).c_str());
        replay = std::make_shared<const Replay>(std::move(*taken));
    }
    std::string problem;
    const auto watch = [&](ReplayPart part, auto&& run) {
        const std::unique_ptr<ReplayRace> race = ReplayRace::open(drawing.assets, replay, part, {}, problem);
        expect(race != nullptr, ("it can be watched " + problem).c_str());
        if (race) {
            Hands watcher(drawing, choices, folder, 60, {}, {}, race.get());
            run(*race, watcher);
        }
        expect(silentSound().music().muted == 0, "the music comes back after it");
    };
    const auto ownPlace = [&](const ReplayRace& race) { return race.world().riders.find(replay->own_riders[0])->machine.draw_pos; };
    watch(ReplayPart::WHOLE_RACE, [&](ReplayRace& race, Hands& watcher) {
        watcher.go(2);
        const auto& riders = race.world().riders;
        bool has_waiting = false;
        for (const auto [id, rider] : riders) {
            has_waiting = has_waiting || !rider.is_active;
        }
        expect(has_waiting, "some police haven't been called");
        bool is_active = true;
        for (std::uint32_t i = 0; i < riders.size() + 1; i++) {
            race.watchNext(1);
            is_active = is_active && race.watched() != nullptr && race.watched()->is_active;
        }
        expect(is_active, "nobody can watch them where they wait");
        while (race.ownRiders()[0] != replay->own_riders[0]) {
            race.watchNext(1);
        }
        watcher.tap(SDL_SCANCODE_RIGHT);
        watcher.go(0.5);
        watcher.picture("replay");
        expect(race.seconds() > 11 && race.seconds() < 14, std::format("Right goes ten seconds on, to {:.1f}", race.seconds()).c_str());
        expect(race.world().rules.steps_per_second == replay->steps_per_second, "in the race's own steps");
        watcher.tap(SDL_SCANCODE_SPACE);
        watcher.go(0.5);
        const float stopped = race.seconds();
        watcher.go(1);
        expect(race.isPaused() && race.seconds() == stopped, "Space stops it");
        watcher.click(ReplayBar::buttonRect(ReplayBar::Button::BACK, watcher.screen.windows()[0]->width()));
        watcher.go(0.5);
        expect(race.isPaused() && std::abs(race.seconds() - (stopped - 10)) < 0.2f, "a click goes back while it stands still");
        watcher.picture("replay_paused");
        watcher.click(ReplayBar::buttonRect(ReplayBar::Button::PLAY, watcher.screen.windows()[0]->width()));
        watcher.tap(SDL_SCANCODE_DOWN);
        watcher.tap(SDL_SCANCODE_DOWN);
        const float slow_from = race.seconds();
        watcher.go(4);
        expect(race.speed() == 0.25f && std::abs(race.seconds() - slow_from - 1) < 0.2f, "and at a quarter of the speed a second takes four");
        watcher.button(1, SDL_GAMEPAD_BUTTON_DPAD_UP, true);
        watcher.button(1, SDL_GAMEPAD_BUTTON_DPAD_UP, true);
        const Rider* const before = race.watched();
        const std::string name = before->name;
        watcher.button(1, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, true);
        watcher.go(0.5);
        expect(race.speed() == 1 && race.watched()->name != name, "a gamepad does it too: somebody else is watched");
        watcher.button(1, SDL_GAMEPAD_BUTTON_NORTH, true);
        watcher.go(0.5);
        watcher.picture("replay_other");
        const SDL_FRect line = ReplayBar::timeRect(watcher.screen.windows()[0]->width());
        watcher.click({line.x + line.w - 2, line.y, 2, line.h});
        watcher.go(2);
        const float off = RR_vec3Distance(ownPlace(race), places[0]);
        expect(race.isPaused() && off == 0, std::format("at the end it stops, where the race did: {} m away", off).c_str());
        expect(race.world().sky.weather.rain == 1, "with what was changed in the race");
        watcher.tap(SDL_SCANCODE_SPACE);
        watcher.go(0.5);
        expect(!race.isPaused() && race.seconds() < 2, "from there it begins anew");
        watcher.tap(SDL_SCANCODE_ESCAPE);
        watcher.go(0.1);
        expect(watcher.screen.isDone() && !watcher.screen.hasEnded(), "Escape leaves it");
    });
    std::printf("      %zu crashes\n", replay->crashes.size());
    expect(!replay->crashes.empty(), "somebody crashed");
    watch(ReplayPart::CRASHES, [&](ReplayRace& race, Hands& watcher) {
        const auto shownIn = [&](double seconds) {
            const float before = race.seconds();
            watcher.go(seconds);
            return race.seconds() - before;
        };
        const std::size_t count = race.crashCount();
        watcher.go(0.5);
        const float usual = shownIn(1);
        watcher.key(SDL_SCANCODE_L, true);
        const float slow = shownIn(1);
        watcher.picture("replay_crash");
        watcher.key(SDL_SCANCODE_L, false);
        const float again = shownIn(1);
        expect(std::abs(usual - 1) < 0.1f && std::abs(slow - 0.3f) < 0.1f && std::abs(again - 1) < 0.1f, std::format("they run as fast as the race, and slowly while L is held: {:.2f}, {:.2f}, {:.2f}", usual, slow, again).c_str());
        watcher.button(1, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, true);
        expect(race.isSlow(), "LB does it too");
        watcher.button(1, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, false);
        expect(!race.isSlow() && race.crash() == 0, "until it is let go");
        for (int i = 0; i < 60 && !watcher.screen.isDone(); i++) {
            watcher.go(1);
        }
        expect(watcher.screen.isDone() && count > 0, std::format("{} best crashes are shown, and then it is over", count).c_str());
    });
    watch(ReplayPart::CRASHES, [&](ReplayRace&, Hands& watcher) {
        watcher.go(0.5);
        watcher.button(1, SDL_GAMEPAD_BUTTON_EAST, true);
        watcher.go(0.1);
        expect(watcher.screen.isDone(), "one button skips them");
    });
    // One can look around there, with any gamepad and with the mouse.
    watch(ReplayPart::CRASHES, [&](ReplayRace& race, Hands& watcher) {
        watcher.go(0.5);
        watcher.tap(SDL_SCANCODE_L);
        const auto turned = [&](auto&& turn) {
            const auto way = [&] {
                const Vec3d eye = watcher.eye();
                const auto& at = race.watched()->machine.draw_pos;
                return std::atan2(static_cast<float>(eye.y - at.y), static_cast<float>(eye.x - at.x));
            };
            const float before = way();
            turn();
            return std::abs(std::remainder(way() - before, 2 * std::numbers::pi_v<float>));
        };
        watcher.key(SDL_SCANCODE_L, true);  // slowly, so that the rider himself hardly turns
        const float alone = turned([&] { watcher.go(0.4); });
        const float with_stick = turned([&] {
            watcher.axis(1, SDL_GAMEPAD_AXIS_RIGHTX, 1);
            watcher.go(0.4);
        });
        watcher.axis(1, SDL_GAMEPAD_AXIS_RIGHTX, 0);
        watcher.go(0.1);
        const float with_mouse = turned([&] {
            for (int i = 0; i < 10; i++) {
                SDL_Event event = {};
                event.type = SDL_EVENT_MOUSE_MOTION;
                event.motion.windowID = SDL_GetWindowID(watcher.screen.windows()[0]->window());
                event.motion.xrel = 60;
                watcher.send(event);
                watcher.go(0.02);
            }
        });
        expect(with_stick > alone + 0.3f && with_mouse > alone + 0.3f, std::format("the camera turns in the highlights: {:.2f} by itself, {:.2f} with the stick, {:.2f} with the mouse", alone, with_stick, with_mouse).c_str());
    });
    // As if there had been three crashes.
    Replay three = *replay;
    three.crashes.clear();
    for (std::uint16_t number = 0; number < 3; number++) {
        const RiderId rider = {static_cast<decltype(RiderId::index)>(three.own_riders[0].index + number), three.own_riders[0].generation};  // never the same one twice
        three.crashes.push_back({(4 + number * 7u) * three.steps_per_second, rider, 500});
    }
    replay = std::make_shared<const Replay>(std::move(three));
    watch(ReplayPart::CRASHES, [&](ReplayRace& race, Hands& watcher) {
        watcher.go(0.5);
        watcher.tap(SDL_SCANCODE_R);
        watcher.go(0.5);
        expect(race.crashCount() == 3 && race.crash() == 1 && race.seconds() > 9 && race.seconds() < 10, "R shows the next one");
        watcher.button(1, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, true);
        watcher.go(0.5);
        expect(race.crash() == 2 && race.seconds() > 16 && race.seconds() < 17, "and so does RB");
        watcher.tap(SDL_SCANCODE_R);
        watcher.go(0.1);
        expect(watcher.screen.isDone(), "after the last one it is over");
    });
}

// The same steps, only later one after the other, and the pictures glide between them.
void testSlowMotion(Drawing& drawing, const std::string& folder) {
    Hands ride(drawing, choose("base:track_milk_run"), folder);
    ride.waitForStart();
    const auto stepsIn = [&](double seconds) {
        const std::uint32_t before = ride.world().step;
        ride.go(seconds);
        return static_cast<int>(ride.world().step - before);
    };
    const int usual = stepsIn(2);
    ride.race.edit([](World& world, const WorldMap&) { world.time_speed = 0.1f; });
    ride.go(0.5);
    const int slow = stepsIn(4);
    ride.race.edit([](World& world, const WorldMap&) { world.time_speed = 1; });
    ride.go(0.5);
    const int again = stepsIn(2);
    expect(std::abs(slow * 5 - usual) <= 5 && std::abs(again - usual) <= 1, std::format("{} steps in 2 s, in slow motion {} in 4 s, and then {} again", usual, slow, again).c_str());
}

// How long a picture takes with everything on, at a player's usual settings. In real time, with as many pictures as this PC can do.
void testSpeed(Drawing& drawing, const std::string& folder) {
    struct Scene {
        const char* name;
        bool bikes, lamps, windows;
        float sun_height;
        Weather weather;
        bool is_city = false, has_halos = true;
    };
    Weather clouds, rain;
    clouds.fog_clouds = 1;
    rain.rain = rain.clouds = rain.wind = rain.wet_road = rain.fog_clouds = 1;
    const Scene scenes[] = {{"plain", false, false, false, 45, {}},  {"day", false, false, false, 45, {}},   {"night", false, false, false, -36, {}}, {"bikes", true, false, false, -36, {}},
                            {"lamps", false, true, false, -36, {}},  {"windows", false, false, true, -36, {}}, {"lights", true, true, true, -36, {}},     {"fog", true, true, true, -36, clouds},
                            {"mist", false, false, false, -36, clouds},   {"rain", true, true, true, -36, rain},
                            {"city", true, true, true, -36, {}, true, false}, {"halos", true, true, true, -36, {}, true}};
    for (const Scene& scene : scenes) {
        RaceChoices choices = choose(scene.is_city ? litTrack(drawing).c_str() : "base:track_milk_run", 1);
        choices.computer_riders.count = 11;
        Hands ride(drawing, choices, folder);
        ride.settings.aspect_ratio = 1;
        ride.settings.draw_distance = scene.is_city ? 2 : 1;
        ride.settings.has_halos = scene.has_halos;
        ride.settings.detail_distance = 2;
        ride.settings.has_sunlight = ride.settings.has_shadows = std::strcmp(scene.name, "plain") != 0;
        ride.race.hands = [&](const Rider& rider, std::size_t) { return roadInput(ride.world(), rider, 0); };
        ride.waitForStart();
        World& world = const_cast<World&>(ride.world());
        world.sky.sun_height = scene.sun_height;
        world.sky.weather = scene.weather;
        world.road_lights = {scene.bikes, scene.lamps, scene.windows};
        for (auto [id, rider] : world.riders) {
            rider.has_lights = scene.bikes;
        }
        drawing.renderer->setSettings(renderSettings(ride.settings));
        SDL_SetWindowSize(ride.screen.windows()[0]->window(), 2560, 1440);
        ride.go(2);
        int pictures = 0;
        double draw_ms = 0, wait_ms = 0, gpu_ms = 0;
        constexpr double SECONDS = 4;
        const Uint64 start = SDL_GetTicksNS(), zero = ride.now();
        while (SDL_GetTicksNS() - start < static_cast<Uint64>(SECONDS * 1e9)) {
            reportAlive();
            ride.drawAt(zero + (SDL_GetTicksNS() - start));
            const RenderStats& stats = drawing.renderer->stats();
            pictures++;
            draw_ms += stats.cpu_ms;
            wait_ms += stats.wait_ms;
            for (const RenderStats::Pass& pass : stats.passes) {
                gpu_ms += pass.gpu_ms;
            }
        }
        const double all_ms = static_cast<double>(SDL_GetTicksNS() - start) / 1e6 / pictures;
        std::printf("      SPEED %-7s %5.0f pictures a second: %.2f ms, of that drawing %.2f and waiting %.2f; the card %.2f, %llu instances\n", scene.name, 1000 / all_ms, all_ms, draw_ms / pictures, wait_ms / pictures,
                    gpu_ms / pictures, drawing.renderer->stats().instances_drawn);
        for (const RenderStats::Pass& pass : drawing.renderer->stats().passes) {
            std::printf("            %s %.2f ms\n", pass.name.c_str(), pass.gpu_ms);
        }
    }
}

// Hats and plates, in pictures to look at: several bikes, falls, the finish, and all levels of detail.
void testAttachmentPictures(Drawing& drawing, const std::string& folder) {
    std::vector<std::string> problems;
    const std::vector<Mod> mods = orderMods(readMods(modsWithAttachments(folder) / "mods", problems), problems);
    // What is on the graphics card. What was removed goes some pictures later, and the renderer keeps an earlier race's
    // views for 30 pictures more.
    const auto memoryNow = [&] {
        Frame frame;
        frame.image = drawing.renderer->addImage(64, 64);
        for (int i = 0; i < 40; i++) {
            drawing.renderer->draw({&frame, 1});
        }
        drawing.renderer->waitUntilIdle();
        drawing.renderer->remove(frame.image);
        return drawing.renderer->stats().memory_used;
    };
    {
        World content;
        content.content = raceContent(drawing.assets);
        std::string error;
        expect(makeLuaScripts()->load(mods, content, error) && error.empty(), "the mod loads");
        const std::uint64_t memory_before = memoryNow();
        std::uint64_t memory_with = 0;
        for (int i = 0; i < 10; i++) {
            const ModModels loaded(*drawing.renderer, mods, content.content.attachments);
            memory_with = memoryNow();
        }
        const std::uint64_t memory_after = memoryNow();
        std::printf("      %.1f KB on the card with the mod's models\n", static_cast<double>(memory_with - memory_before) / 1024);
        expect(memory_with > memory_before && memory_after == memory_before, "ten races later nothing of them is left on the graphics card");
        const ModModels models(*drawing.renderer, mods, content.content.attachments);
        expect(models.models().uploaded.size() == 2, "its models are on the graphics card");
        const auto countOf = [&](const RaceShow& show, RiderId rider) {
            const auto shown = std::ranges::find(show.riders, rider, &ShownRider::id);
            return shown != show.riders.end() ? shown->attachments.size() : 0;
        };
        const char* BIKES[] = {"bike_dumoto_500", "bike_razorback_1600", "bike_scootster_125", "bike_executioner", "bike_hammerhead", "bike_police_cruiser", "bike_dmg_750", "bike_rattler_1500", "bike_firecracker_1300"};
        int fallen = 0;
        for (std::size_t number = 0; number < std::size(BIKES); number++) {
            RaceChoices choices = choose("base:track_milk_run");
            choices.players[0].bike = idOf((std::string("base:") + BIKES[number]).c_str());
            choices.players[0].rider = static_cast<int>(number) * 2;
            LocalRace race(drawing.assets, choices, OriginalBugs::defaults(BugScope::IN_RACE), 1);
            World& world = const_cast<World&>(race.world());
            world.content.attachments = content.content.attachments;
            const RiderId id = race.ownRiders()[0];
            attachUsual(world, *world.riders.find(id));
            attach(*world.riders.find(id), idOf("test_attachments:bat"));
            RaceShow show(drawing.assets, drawing.uploaded, &models.models());
            RaceLook look;
            std::vector<RideEvent> events;
            const auto step = [&](const RiderInput& input) {
                reportAlive();
                events.clear();
                race.step({&input, 1}, events);
                show.step(race.world());
            };
            const auto save = [&](const char* what) { saveSheet(drawing, show, race.world(), look, std::format("{}/worn_{}_{}.ppm", folder, BIKES[number], what)); };
            for (int i = 0; i < 25 * 9; i++) {
                step(roadInput(race.world(), *race.world().riders.find(id), 0));
            }
            expect(countOf(show, id) == 3, BIKES[number]);
            save("rides");
            if (number < 2) {
                look.detail_distance = 0.3f;
                save("simpler");
                look.detail_distance = 0.06f;
                save("simplest");
                look.detail_distance = 1;
                // As he celebrates, and then a fall.
                World finished = race.world();
                finished.riders.find(id)->finish_step = finished.step - 25;
                finished.riders.find(id)->finish_pose = static_cast<int>(number);
                RaceShow at_finish(drawing.assets, drawing.uploaded, &models.models());
                for (int i = 0; i < 25; i++) {
                    finished.step++;
                    at_finish.step(finished);
                }
                saveSheet(drawing, at_finish, finished, look, std::format("{}/worn_{}_finish.ppm", folder, BIKES[number]));
                RiderInput wild;
                wild.throttle = 255;
                for (int i = 0; i < 25 * 60 && !race.world().riders.find(id)->machine.tumbling; i++) {
                    wild.steer = i % 100 < 50 ? 127 : -127;
                    step(wild);
                }
                fallen += race.world().riders.find(id)->machine.tumbling ? 1 : 0;
                for (int i = 0; i < 12; i++) {
                    step({});
                }
                save("falls");
            }
        }
        expect(fallen == 2, "both fell off");

        // What it costs: 200 riders with 4 things each, side by side.
        World crowd;
        crowd.content = content.content;
        crowd.content.attachments.kinds.add(idOf("test:chain"), {.model = baseId(MODEL_WEAPON_CHAIN), .on = AttachTo::BIKE, .place = "left_side"});
        startRace(crowd, idOf("base:track_milk_run"));
        const auto& start = crowd.content.tracks.find(crowd.track)->path->start_place;
        for (int i = 0; i < 200; i++) {
            Rider& rider = *crowd.riders.find(addRider(crowd, "Rider", crowd.content.bikes[static_cast<std::uint32_t>(i) % 20].id, RiderControl::COMPUTER));
            rider.machine.rider_on = true;
            rider.machine.body.pos = rider.body.body.pos = {start.x + static_cast<float>(i % 10) * 2, start.y + static_cast<float>(i / 10) * 3, 0};
            attach(rider, idOf("test_attachments:bat"));
            attach(rider, idOf("test:chain"));
        }
        double milliseconds[2];
        std::size_t instances[2];
        for (const bool is_dressed : {false, true}) {
            RaceShow show(drawing.assets, drawing.uploaded, &models.models());
            show.step(crowd);
            for (ShownRider& rider : show.riders) {
                if (!is_dressed) {
                    rider.attachments.clear();
                }
            }
            std::vector<RaceView> views(1, RaceView((*crowd.riders.begin()).id));
            views[0].step(show, 1, {drawing.assets.world, crowd.content.ride_tuning.surfaces}, RaceLook{}.bugs, crowd.rules.stepSeconds());
            show.draw(1, 0.01f, {}, views);
            constexpr int ROUNDS = 200;
            const Uint64 begin = SDL_GetTicksNS();
            for (int i = 0; i < ROUNDS; i++) {
                show.draw(1, 0.001f, {}, views);
            }
            milliseconds[is_dressed] = static_cast<double>(SDL_GetTicksNS() - begin) / 1e6 / ROUNDS;
            const Scene around;
            instances[is_dressed] = views[0].toView(around).only_here->instances.size();
            reportAlive();
        }
        std::printf("      posing 200 riders takes %.3f ms, with 4 things each %.3f ms; %zu things of %zu are near enough to draw\n", milliseconds[0], milliseconds[1], instances[1] - instances[0], std::size_t{800});
        expect(instances[1] > instances[0] + 300 && milliseconds[1] < milliseconds[0] + 1, "they cost little");
    }
}

// As players have it: the host's program has the mod, the other one fetches it, and both see what everybody wears.
void testAttachmentsOnline(Drawing& drawing, const std::string& folder) {
    const fs::path host_folder = modsWithAttachments(folder);
    const fs::path guest_folder = fs::path(folder) / "guest_attachments";
    fs::remove_all(guest_folder);
    fs::create_directories(guest_folder / "mods");
    fs::copy(fs::path(PORT_FOLDER) / "mods/base", guest_folder / "mods/base", fs::copy_options::recursive);
    RaceChoices choices[] = {choose("base:track_milk_run"), choose("base:track_milk_run", 2)};  // two at the guest's PC
    choices[0].computer_riders.count = 6;
    Settings settings = Hands::startSettings();
    const auto data = [&](const fs::path& own) { return GameData{drawing.assets.world, drawing.assets.tracks, raceContent(drawing.assets), own}; };
    std::string problem;
    std::unique_ptr<OnlineGame> games[2];
    int port = 18865;
    for (; !games[0] && port < 18875; port++) {
        problem.clear();
        games[0] = OnlineGame::host(data(host_folder), choices[0], settings.bugs, {port, false, true}, problem);
    }
    games[1] = OnlineGame::join(data(guest_folder), choices[1], "127.0.0.1:" + std::to_string(port - 1), problem);
    expect(games[0] && games[1], ("a game with the mod is hosted and joined " + problem).c_str());
    const auto waitFor = [&](const auto& is_done) {
        for (int i = 0; i < 3000 && !is_done(); i++) {
            for (const auto& game : games) {
                game->update(SDL_GetTicksNS());
                if (game->client().state() == ClientState::ASKING_FOR_MODS) {
                    game->client().answerMods(true);
                }
            }
            reportAlive();
            SDL_Delay(5);
        }
        return is_done();
    };
    expect(waitFor([&] { return games[0]->client().players().size() == 3 && games[1]->client().players().size() == 3; }), "the guest fetches the mod and is in the lobby");
    games[0]->startRace(choices[0], settings.bugs);
    expect(waitFor([&] { return games[0]->wantsRace() && games[1]->wantsRace(); }), "the race begins for both");
    std::optional<OnlineRide> rides[2];
    std::optional<GameUi> uis[2];
    std::unique_ptr<RaceScreen> screens[2];
    for (int i = 0; i < 2; i++) {
        rides[i].emplace(*games[i]);
        uis[i].emplace(settings).setOnlineGame([&games, i] { return games[i].get(); });
        screens[i] = std::make_unique<RaceScreen>(drawing, *rides[i], withLauncher(uis[i].value(), settings), settings, folder + "/settings.txt", choices[i], nullptr, silentSound());
    }
    const auto go = [&](double seconds) {
        for (const Uint64 end = SDL_GetTicksNS() + static_cast<Uint64>(seconds * 1e9); SDL_GetTicksNS() < end;) {
            reportAlive();
            SDL_PumpEvents();
            for (const auto& screen : screens) {
                screen->draw(SDL_GetTicksNS());
            }
        }
    };
    const auto look = [&](const char* name) {
        for (int i = 0; i < 2; i++) {
            const World& world = rides[i]->world();
            bool have_all = world.riders.size() == 9;
            for (const auto [id, rider] : world.riders) {
                have_all = have_all && rider.attachments.size() >= 2;
            }
            expect(have_all, i == 0 ? "all have hats and plates at the host's" : "and at the guest's");
            const ImageId image = drawing.renderer->addImage(1280, 720);
            Frame frame = screens[i]->frame(0, 1280, 720);
            frame.window = {};
            frame.image = image;
            const auto drawn_at_rest = std::ranges::count_if(frame.views[0].only_here->instances, [](const Instance& instance) { return instance.first_pose == Instance::AT_REST; });
            expect(drawn_at_rest >= 8, "and they are drawn");
            expect(drawing.renderer->draw({&frame, 1}) == DrawResult::DRAWN, "a picture is drawn");
            savePicture(drawing.renderer->readImage(image), std::format("{}/worn_online_{}_{}.ppm", folder, name, i));
            drawing.renderer->remove(image);
        }
    };
    go(7);
    look("race");
    rides[0]->restart();
    go(4);
    look("again");
}

// Two players at the host's PC, who share a window and chat with each other.
// Whose first player is wrecked at once, as far as the screen knows.
class WreckedRace : public NetRace {
public:
    using NetRace::NetRace;
    const World& world() const override {
        m_shown = NetRace::world();
        if (is_wrecked) {
            m_shown.riders.find(ownRiders()[0])->info.wrecked = true;
        }
        return m_shown;
    }
    bool is_wrecked = false;

private:
    mutable World m_shown;
};

void testOnlineSplit(Drawing& drawing, const std::string& folder) {
    RaceChoices choices = choose("base:track_milk_run", 2);
    choices.computer_riders.count = 3;
    Settings settings = Hands::startSettings();
    std::string problem;
    std::unique_ptr<OnlineGame> game;
    for (int port = 18775; !game && port < 18785; port++) {
        problem.clear();
        game = OnlineGame::host({drawing.assets.world, drawing.assets.tracks, raceContent(drawing.assets), fs::path(folder) / "no_mods_here"}, choices, settings.bugs, {port, false}, problem);
    }
    expect(game != nullptr, ("two players host at one PC " + problem).c_str());
    const auto waitFor = [&](const auto& is_done) {
        for (int i = 0; i < 2000 && !is_done(); i++) {
            game->update(SDL_GetTicksNS());
            reportAlive();
            SDL_Delay(5);
        }
        return is_done();
    };
    expect(waitFor([&] { return game->client().players().size() == 2; }), "both are there");
    expect(game->say("From before the race") && waitFor([&] { return game->lobby().chat.size() == 1; }), "one writes in the lobby");
    game->startRace(choices, settings.bugs);
    expect(waitFor([&] { return game->wantsRace(); }), "the race begins");
    WreckedRace race(*game);
    GameUi ui(settings);
    ui.setOnlineGame([&] { return game.get(); });
    RaceScreen screen(drawing, race, ui, settings, folder + "/settings.txt", choices, nullptr, silentSound());
    const auto go = [&](double seconds) {
        for (const Uint64 end = SDL_GetTicksNS() + static_cast<Uint64>(seconds * 1e9); SDL_GetTicksNS() < end;) {
            reportAlive();
            SDL_PumpEvents();
            screen.draw(SDL_GetTicksNS());
        }
    };
    go(1);
    expect(game->say("I am right behind you, look out", 1) && game->say("No", 0), "both write during the race");
    go(1);
    const auto isShown = [](const char* text) { return std::ranges::any_of(s_drawn, [&](const ShownText& drawn) { return drawn.text.find(text) != std::string::npos; }); };
    for (const Size& size : PICTURE_SIZES) {
        const ImageId image = drawing.renderer->addImage(size.width, size.height);
        s_drawn.clear();
        watchDrawnText(onDrawnText);
        Frame frame = screen.frame(0, size.width, size.height);
        watchDrawnText(nullptr);
        frame.window = {};
        frame.image = image;
        expect(drawing.renderer->draw({&frame, 1}) == DrawResult::DRAWN && isShown("I am right") && isShown(": No") && !isShown("From before"),
               "a split window shows the lines of this race, not those of the lobby");
        savePicture(drawing.renderer->readImage(image), std::format("{}/online_split_{}x{}.ppm", folder, size.width, size.height));
        drawing.renderer->remove(image);
    }
    go(9);
    s_drawn.clear();
    watchDrawnText(onDrawnText);
    screen.frame(0, 1280, 720);
    watchDrawnText(nullptr);
    expect(!s_drawn.empty() && !isShown("I am right"), "and only for some seconds");

    const auto isWatching = [&] {
        s_drawn.clear();
        watchDrawnText(onDrawnText);
        screen.frame(0, 1280, 720);
        watchDrawnText(nullptr);
        return isShown(langText("race.watching.help").c_str());
    };
    expect(!isWatching(), "who rides watches nobody");
    race.is_wrecked = true;
    go(0.5);
    expect(!isWatching(), "whoever is wrecked sees it");
    go(4);
    expect(isWatching() && isShown(langText("race.watching", {{"name", race.world().riders.find(race.ownRiders()[1])->name}}).c_str()), "and then watches the other player");
    const ImageId image = drawing.renderer->addImage(1280, 720);
    Frame frame = screen.frame(0, 1280, 720);
    frame.window = {};
    frame.image = image;
    expect(drawing.renderer->draw({&frame, 1}) == DrawResult::DRAWN, "which can be drawn");
    savePicture(drawing.renderer->readImage(image), folder + "/online_watching.ppm");
    drawing.renderer->remove(image);
    SDL_Event click = {};
    click.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    click.button.button = SDL_BUTTON_LEFT;
    click.button.windowID = SDL_GetWindowID(screen.windows()[0]->window());
    int width = 0;
    int height = 0;
    SDL_GetWindowSize(screen.windows()[0]->window(), &width, &height);
    click.button.x = static_cast<float>(width) / 2;
    click.button.y = static_cast<float>(height) / 4;
    screen.handleEvent(click);
    go(0.2);
    expect(isWatching() && !isShown(langText("race.watching", {{"name", race.world().riders.find(race.ownRiders()[1])->name}}).c_str()), "a click goes on to somebody else");

    // Somebody comes while they ride.
    RaceChoices late_choices = choose("base:track_bayside");
    const std::unique_ptr<OnlineGame> late = OnlineGame::join({drawing.assets.world, drawing.assets.tracks, raceContent(drawing.assets), fs::path(folder) / "no_mods_here"}, late_choices, game->address(), problem);
    expect(late != nullptr && waitFor([&] {
               late->update(SDL_GetTicksNS());
               return late->wantsRace();
           }),
           "whoever joins during a race goes there at once");
    NetRace late_race(*late);
    GameUi late_ui(settings);
    late_ui.setOnlineGame([&] { return late.get(); });
    RaceScreen late_screen(drawing, late_race, late_ui, settings, folder + "/settings.txt", late_choices, nullptr, silentSound());
    for (const Uint64 end = SDL_GetTicksNS() + 3 * SDL_NS_PER_SECOND; SDL_GetTicksNS() < end;) {
        reportAlive();
        SDL_PumpEvents();
        screen.draw(SDL_GetTicksNS());
        late_screen.draw(SDL_GetTicksNS());
    }
    s_drawn.clear();
    watchDrawnText(onDrawnText);
    late_screen.frame(0, 1280, 720);
    watchDrawnText(nullptr);
    expect(isShown(langText("race.watching.help").c_str()) && late_race.world().riders.find(late_race.ownRiders()[0]) == nullptr, "and watches the others");
    const std::string wrong = late_ui.scripts().takeMessage();
    expect(wrong.empty(), ("without anything going wrong " + wrong).c_str());
}

void testPlayers(Drawing& drawing, const std::string& folder) {
    for (const int players : {2, 3, 4}) {
        Hands ride(drawing, choose("base:track_bayside", players), folder);
        ride.key(SDL_SCANCODE_W, true);
        ride.waitForStart();
        ride.go(2);
        ride.key(SDL_SCANCODE_UP, true);
        ride.go(4);
        expect(ride.speed(0) > 10 && ride.speed(1) > 5, "both sides of the keyboard ride");
        expect(players < 3 || ride.speed(2) < 5, "who has nothing stands");
        ride.picture("race_split_" + std::to_string(players));
        ride.tap(SDL_SCANCODE_RETURN);
        expect(ride.screen.menu() != nullptr, "the second player can pause too");
        ride.picture("race_split_pause_" + std::to_string(players));
    }
    Hands ride(drawing, choose("base:track_bayside", 2, GameMode::THRASH, true), folder);
    expect(ride.screen.windows().size() == 2, "two windows");
    ride.key(SDL_SCANCODE_UP, true);
    ride.waitForStart();
    ride.go(4);
    expect(ride.speed(1) > 10, "the second player rides in his window");
    ride.picture("race_window_1", 0);
    ride.picture("race_window_2", 1);
    ride.mouse({500, 500}, SDL_BUTTON_RIGHT, 1);
    expect(ride.screen.menu() != nullptr && &ride.screen.menu()->place() == ride.screen.windows()[1].get(), "the menu opens in the window that was clicked");
    ride.mouse({500, 500}, SDL_BUTTON_RIGHT, 0);
    expect(ride.screen.menu() != nullptr, "clicks in the other one don't count for it");
    ride.picture("race_window_pause_1", 0);
    ride.picture("race_window_pause_2", 1);
    SDL_Event close = {};
    close.type = SDL_EVENT_WINDOW_CLOSE_REQUESTED;
    close.window.windowID = SDL_GetWindowID(ride.screen.windows()[1]->window());
    ride.screen.handleEvent(close);
    expect(ride.screen.isDone(), "closing a window leaves the race");
}

int windowCount() {
    int count = 0;
    SDL_free(SDL_GetWindows(&count));
    return count;
}

// Launcher and race take turns in the program's window. Here plain colours are the launcher.
void testProgramWindow(Drawing& drawing, const std::string& folder) {
    SDL_Window* const window = SDL_CreateWindow("Launcher", 960, 540, SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
    expect(window != nullptr, "the program's window opens");
    SDL_SetWindowPosition(window, 90, 70);
    SDL_SyncWindow(window);
    const auto place = [window] {
        SDL_Rect result;
        SDL_SyncWindow(window);
        SDL_GetWindowPosition(window, &result.x, &result.y);
        SDL_GetWindowSize(window, &result.w, &result.h);
        return result;
    };
    const SDL_Rect before = place();
    const int windows_before = windowCount();
    Settings settings = Hands::startSettings();
    bool can_launcher_draw = true;
    for (int number = 0; number < 6; number++) {
        SDL_Renderer* const renderer = SDL_CreateRenderer(window, "vulkan");
        can_launcher_draw = can_launcher_draw && renderer != nullptr;
        for (int picture = 0; picture < 5; picture++) {
            SDL_SetRenderDrawColor(renderer, 200, 0, 0, 255);
            can_launcher_draw = SDL_RenderClear(renderer) && SDL_RenderPresent(renderer) && can_launcher_draw;
        }
        SDL_DestroyRenderer(renderer);

        const bool has_own_windows = number % 3 == 2;
        const int players = has_own_windows ? 3 : 1;
        RaceChoices choices = choose("base:track_milk_run", players, GameMode::THRASH, has_own_windows);
        LocalRace race(drawing.assets, choices, settings.bugs, 1);
        GameUi ui(settings);
        RaceScreen screen(drawing, race, ui, settings, folder + "/settings.txt", choices, window, silentSound());
        expect(screen.hasWindows() && screen.windows()[0]->window() == window, "the first player rides in the program's window");
        expect(windowCount() == windows_before + players - 1, "there are only new ones for the others");
        int drawn = 0;
        for (int picture = 0; picture < 400 && drawn < 10; picture++) {
            reportAlive();
            SDL_PumpEvents();
            drawn += screen.draw(SDL_GetTicksNS()) == DrawResult::DRAWN;
            SDL_Delay(2);
        }
        expect(drawn == 10, "the race is drawn in it");
        if (!has_own_windows) {
            const SDL_Rect now = place();
            expect(SDL_RectsEqual(&now, &before), "it stays where it is");
        }
        SDL_Event close = {};
        close.type = SDL_EVENT_WINDOW_CLOSE_REQUESTED;
        close.window.windowID = SDL_GetWindowID(window);
        screen.handleEvent(close);
        expect(screen.wantsQuit() == !has_own_windows && screen.isDone() == has_own_windows, "closing it ends the program, but with several windows only the race");
    }
    const SDL_Rect after = place();
    std::printf("      before %d,%d %dx%d, after %d,%d %dx%d\n", before.x, before.y, before.w, before.h, after.x, after.y, after.w, after.h);
    expect(can_launcher_draw, "the launcher can draw again after each race");
    expect(SDL_RectsEqual(&after, &before) && std::string(SDL_GetWindowTitle(window)) == "Launcher", "afterwards the window is as it was");
    expect(windowCount() == windows_before, "and the only one");
    SDL_DestroyWindow(window);
}

void testMouseRide(Drawing& drawing, const std::string& folder) {
    RaceChoices choices = choose("base:track_the_wall");
    choices.players[0].device = DEVICE_MOUSE;
    Hands ride(drawing, choices, folder);
    ride.waitForStart();
    ride.mouse({720, 500}, SDL_BUTTON_LEFT);
    ride.go(4);
    expect(ride.speed() > 10 && ride.screen.menu() == nullptr, "the left mouse button is the throttle");
    const float before = ride.rider().machine.body.euler.z;
    ride.mouse({1100, 500});
    ride.go(1);
    const float turned = before - ride.rider().machine.body.euler.z;
    std::printf("      turned by %.2f\n", turned);
    expect(turned > 0.03f || ride.rider().machine.tumbling, "the pointer steers");
}

// The shapes of the picture, on screens of several shapes.
void testAspectRatios(Drawing& drawing, const std::string& folder) {
    RaceChoices choices = choose("base:track_milk_run", 1);
    choices.computer_riders.count = 8;
    Hands ride(drawing, choices, folder);
    ride.waitForStart();
    ride.go(3);
    // The outermost columns in the middle of the picture are black where there are bars.
    const auto hasBars = [&](int width, int height, int aspect) {
        ride.settings.aspect_ratio = aspect;
        drawing.renderer->setSettings(renderSettings(ride.settings));
        const Picture picture = ride.look(width, height);
        savePicture(picture, std::format("{}/aspect_{}_on_{}x{}.ppm", folder, aspect, width, height));
        int black = 0;
        for (int y = 0; y < height; y++) {
            black += pixelOf(picture, 0, y) == Pixel{0, 0, 0} ? 1 : 0;
        }
        return black == height;
    };
    expect(hasBars(3440, 1440, ASPECT_ORIGINAL) && hasBars(3440, 1440, ASPECT_16_9), "4:3 and 16:9 have bars on an ultra-wide screen");
    expect(!hasBars(3440, 1440, ASPECT_21_9) && !hasBars(3440, 1440, ASPECT_WINDOW), "21:9 fills it, as Fill the window does");
    expect(!hasBars(5120, 1440, ASPECT_32_9) && hasBars(5120, 1440, ASPECT_21_9), "and 32:9 one that is even wider");
}

// Four gamepads with four layouts at once.
void testFourLayouts(Drawing& drawing, const std::string& folder) {
    const FakeGamepad pads[MAX_SCREEN_PLAYERS];
    constexpr SDL_GamepadButton THROTTLE[] = {SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_EAST, SDL_GAMEPAD_BUTTON_WEST, SDL_GAMEPAD_BUTTON_NORTH};
    RaceChoices choices = choose("base:track_bayside", MAX_SCREEN_PLAYERS);
    Controls controls = n64Controls();
    for (int player = 0; player < MAX_SCREEN_PLAYERS; player++) {
        choices.players[player].device = pads[player].device();
        bindPad(controls.players[player], N64_Z, {THROTTLE[player]});
    }
    Hands ride(drawing, choices, folder, 60, {}, controls);
    ride.waitForStart();
    // Each presses the throttle of the next player, which is something else for himself; only the last one his own.
    for (int player = 0; player + 1 < MAX_SCREEN_PLAYERS; player++) {
        ride.button(pads[player].id, THROTTLE[player + 1], true);
    }
    ride.button(pads[3].id, THROTTLE[3], true);
    ride.go(2);
    expect(ride.speed(3) > 5 && ride.speed(0) < 5 && ride.speed(1) < 5 && ride.speed(2) < 5, "of four players only the one rides who presses his own throttle");
    for (int player = 0; player + 1 < MAX_SCREEN_PLAYERS; player++) {
        ride.button(pads[player].id, THROTTLE[player + 1], false);
        ride.button(pads[player].id, THROTTLE[player], true);
    }
    ride.go(3);
    std::printf("      speeds %.1f, %.1f, %.1f, %.1f\n", ride.speed(0), ride.speed(1), ride.speed(2), ride.speed(3));
    bool all_ride = true;
    for (std::size_t player = 0; player < MAX_SCREEN_PLAYERS; player++) {
        all_ride = all_ride && ride.speed(player) > 5;
    }
    expect(all_ride, "and all four at once, each with a layout of his own");
}

// The same without a window, input by input.
void testOwnLayouts() {
    RaceChoices choices;
    choices.player_count = MAX_SCREEN_PLAYERS;
    Controls controls = n64Controls();
    bindPad(controls.players[1], N64_A, {SDL_GAMEPAD_BUTTON_NORTH});
    bindPad(controls.players[2], N64_L, {SDL_GAMEPAD_BUTTON_NORTH});
    bindPad(controls.players[3], N64_C_LEFT, {SDL_GAMEPAD_BUTTON_NORTH});
    RaceInput input(controls);
    input.setDevices(assignDevices(choices, controls, std::vector{PAD_1, PAD_2, PAD_3, PAD_4}));
    for (const SDL_JoystickID pad : {PAD_1, PAD_2, PAD_3, PAD_4}) {
        input.handleEvent(buttonEvent(pad, SDL_GAMEPAD_BUTTON_NORTH, true, 10));
    }
    input.advanceTo(20);
    expect(input.inputOf(0).buttons == RideButtons{} && input.inputOf(1).buttons == RideButtons{RideButton::WHEELIE} && input.inputOf(2).buttons == RideButtons{RideButton::TAUNT} &&
               input.inputOf(3).buttons == RideButtons{RideButton::KICK},
           "the same button is something else for each of four players");
}

// The right stick fights, or it moves the camera and buttons fight.
void testRightStick() {
    RaceChoices choices;
    choices.player_count = 1;
    Controls controls = n64Controls();
    PlayerControls& own = controls.players[0];
    const PlayerControls before = own;
    const Controls defaults = n64Controls();
    RaceInput input(controls);
    input.setDevices(assignDevices(choices, controls, std::vector{PAD_1}));
    Uint64 now = 10;
    const auto send = [&](const SDL_Event& event) {
        input.handleEvent(event);
        now += 10;
        input.advanceTo(now);
        input.advanceTo(now);  // what was only touched is over
    };
    const auto push = [&](float x, float y) {
        send(axisEvent(PAD_1, SDL_GAMEPAD_AXIS_RIGHTX, static_cast<int>(x * 32767), now));
        send(axisEvent(PAD_1, SDL_GAMEPAD_AXIS_RIGHTY, static_cast<int>(y * 32767), now));
    };
    const auto buttons_with = [&](SDL_GamepadButton button) {
        send(buttonEvent(PAD_1, button, true, now));
        const RideButtons buttons = input.inputOf(0).buttons;
        send(buttonEvent(PAD_1, button, false, now));
        return buttons;
    };
    push(1, 0);
    expect(input.inputOf(0).buttons == RideButtons{RideButton::PUNCH} && !input.stickPushOf(0).is_on, "at first the right stick fights");
    expect(buttons_with(SDL_GAMEPAD_BUTTON_WEST) == RideButtons{RideButton::PUNCH}, "and X does nothing more");

    own.right_stick = RIGHT_STICK_CAMERA;
    StickPush camera = input.stickPushOf(0);
    expect(input.inputOf(0) == RiderInput{} && camera.is_on && camera.turn > 0.99f && camera.raise == 0, "with the camera on it, it only turns that");
    push(0, -1);
    camera = input.stickPushOf(0);
    expect(camera.raise < -0.99f && camera.turn == 0, "up looks up: the camera goes down");
    own.right_stick = RIGHT_STICK_CAMERA_FLIPPED;
    expect(input.stickPushOf(0).raise > 0.99f, "or the other way round");
    push(0.2f, 0.1f);  // a worn one may rest there
    camera = input.stickPushOf(0);
    expect(camera.turn == 0 && camera.raise == 0, "a stick that isn't quite in the middle does nothing");
    expect(!camera.goes_back, "nor does it go back by itself");
    send(buttonEvent(PAD_1, SDL_GAMEPAD_BUTTON_RIGHT_STICK, true, now));
    expect(input.stickPushOf(0).goes_back, "a press of the stick brings it back");
    send(buttonEvent(PAD_1, SDL_GAMEPAD_BUTTON_RIGHT_STICK, false, now));
    push(0, 0);
    expect(buttons_with(SDL_GAMEPAD_BUTTON_WEST) == RideButtons{RideButton::KICK} && buttons_with(SDL_GAMEPAD_BUTTON_NORTH) == RideButtons{RideButton::NEXT_WEAPON} &&
               buttons_with(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER) == RideButtons{RideButton::BACKHAND} && buttons_with(SDL_GAMEPAD_BUTTON_EAST) == RideButtons{RideButton::PUNCH},
           "X, Y, RB and B fight instead");
    expect(buttons_with(SDL_GAMEPAD_BUTTON_SOUTH) == RideButtons{RideButton::WHEELIE}, "and the wheelie stays on A");

    // The press that closes a menu.
    const SDL_Event press = buttonEvent(PAD_1, SDL_GAMEPAD_BUTTON_SOUTH, true, now);
    input.handleEvent(press);
    input.ignorePress(press);
    now += 10;
    input.advanceTo(now);
    expect(input.inputOf(0) == RiderInput{}, "the A that a menu took does nothing");
    send(press);
    input.ignorePress(press);
    expect(input.inputOf(0) == RiderInput{}, "nor if the ride knew of it already");
    send(buttonEvent(PAD_1, SDL_GAMEPAD_BUTTON_SOUTH, false, now));
    expect(input.inputOf(0) == RiderInput{} && buttons_with(SDL_GAMEPAD_BUTTON_SOUTH) == RideButtons{RideButton::WHEELIE}, "the next one is");

    // Changing buttons meanwhile.
    expect(bindPad(own, N64_A, {SDL_GAMEPAD_BUTTON_INVALID, SDL_GAMEPAD_AXIS_RIGHTX, 1}).is_refused, "nothing can be put on that stick");
    bindPad(own, N64_A, {SDL_GAMEPAD_BUTTON_WEST});
    expect(own.camera_pad[N64_A].button == SDL_GAMEPAD_BUTTON_WEST && own.camera_pad[N64_C_LEFT].button == SDL_GAMEPAD_BUTTON_SOUTH, "two trade places, as ever");
    for (const PadSet& pads : {before.pad, before.camera_pad, own.camera_pad}) {
        bool is_double = false;
        for (int a = 0; a < N64_INPUT_COUNT; a++) {
            is_double = is_double || std::ranges::count(pads, pads[a]) > 1;
        }
        expect(!is_double, "no button is there twice");
    }
    own.right_stick = RIGHT_STICK_FIGHTS;
    expect(own.pad == before.pad, "and back on the stick all is as before");

    // What opens the settings.
    for (const int right_stick : {RIGHT_STICK_FIGHTS, RIGHT_STICK_CAMERA}) {
        PlayerControls some = defaults.players[0];
        some.right_stick = right_stick;
        const PlayerControls same = some;
        expect(std::ranges::count(some.pad, PadInput{SETTINGS_BUTTON}) + std::ranges::count(some.camera_pad, PadInput{SETTINGS_BUTTON}) == 0, "no layout begins with Back");
        expect(bindPad(some, N64_A, {SETTINGS_BUTTON}).is_refused && some == same, "nothing can be put on Back");
    }
    Controls with_back = defaults;
    expect(bindKey(with_back, 0, N64_A, SETTINGS_KEY).is_refused && with_back == defaults, "nor on F1");
    for (const auto& [name, value] : {std::pair{"key1_a", "F1"}, {"pad1_b", "back"}, {"camera_pad1_b", "back"}, {"camera_pad1_l", ""}}) {
        readControl(with_back, name, value);
    }
    expect(with_back.players[0].keys[N64_A] == SDL_SCANCODE_UNKNOWN && !with_back.players[0].pad[N64_B].exists() && !with_back.players[0].camera_pad[N64_B].exists() &&
               !with_back.players[0].camera_pad[N64_L].exists(),
           "nor by a file, such as one from before that");
    PlayerControls bare = defaults.players[0];
    bare.right_stick = RIGHT_STICK_CAMERA;
    expect(bindPad(bare, N64_B, {SDL_GAMEPAD_BUTTON_WEST}).left_without == N64_C_LEFT && !bare.camera_pad[N64_C_LEFT].exists(), "one knows which move lost its button to one that had none");
    expect(bindPad(bare, N64_C_LEFT, {SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1}).left_without == -1 && bindPad(bare, N64_A, {SDL_GAMEPAD_BUTTON_NORTH}).left_without == -1,
           "but none does to a new button, or in a trade");
    Controls one_less = defaults;
    one_less.players[0].keys[N64_B] = SDL_SCANCODE_UNKNOWN;
    expect(bindKey(one_less, 0, N64_B, one_less.players[0].keys[N64_A]).left_without == N64_A, "the same with keys");
    own.right_stick = RIGHT_STICK_CAMERA;
    expect(buttons_with(SETTINGS_BUTTON) == RideButtons{}, "it does nothing on the ride");
    own.right_stick = RIGHT_STICK_FIGHTS;

    // The settings file, also one that somebody has written by hand.
    Controls read;
    const std::string text = writeControls(controls);
    for (std::size_t from = 0; from < text.size();) {
        const std::size_t end = text.find('\n', from), equals = text.find('=', from);
        readControl(read, text.substr(from, equals - from), text.substr(equals + 1, end - equals - 1));
        from = end + 1;
    }
    expect(read == controls, "both layouts are saved");
    readControl(controls, "camera_pad1_a", "rightx+");
    expect(own.camera_pad[N64_A].button == SDL_GAMEPAD_BUTTON_WEST, "no file puts anything on the camera's stick");
    readControl(controls, "right_stick2", "9");
    readControl(controls, "right_stick3", "1");
    expect(controls.players[1].right_stick == RIGHT_STICK_CAMERA_FLIPPED && controls.players[2].right_stick == RIGHT_STICK_CAMERA && writeControls(controls).find("right_stick3=1\n") != std::string::npos,
           "each player's own is saved");
}

// F1, and Back on a gamepad: from the ride, the pause menu, the results, and while one types.
void testSettingsKey(Drawing& drawing, const std::string& folder) {
    FakeGamepad pad, second_pad;
    RaceChoices choices = choose("base:track_milk_run", 2);
    choices.players[0].device = pad.device();
    choices.players[1].device = second_pad.device();
    Hands ride(drawing, choices, folder);
    const auto isOpen = [&] { return ride.screen.menu() != nullptr && ride.screen.menu()->settingsMenu().isOpen(); };
    const auto back = [&](const FakeGamepad& gamepad) {
        ride.button(gamepad.id, SETTINGS_BUTTON, true);
        ride.button(gamepad.id, SETTINGS_BUTTON, false);
        ride.go(0);
    };
    const auto f1 = [&] {
        ride.tap(SETTINGS_KEY);
        ride.go(0);
    };
    ride.go(0.3);
    f1();
    expect(isOpen(), "F1 opens the settings from the ride");
    ride.go(0.2);
    const std::uint32_t stopped = ride.world().step;
    ride.go(0.5);
    expect(ride.world().step == stopped, "which waits meanwhile");
    ride.picture("settings_from_ride");
    f1();
    ride.go(0.5);
    expect(ride.screen.menu() == nullptr && ride.world().step > stopped, "F1 closes them, and the ride goes on at once");
    back(pad);
    expect(isOpen(), "Back opens them too");
    back(second_pad);
    expect(isOpen(), "the other player's Back is ignored meanwhile");
    ride.button(pad.id, SDL_GAMEPAD_BUTTON_EAST, true);
    ride.button(pad.id, SDL_GAMEPAD_BUTTON_EAST, false);
    ride.go(0);
    expect(ride.screen.menu() == nullptr, "B closes them, and there is no other menu below");
    back(second_pad);
    expect(isOpen(), "his own opens them for him");
    back(second_pad);
    expect(ride.screen.menu() == nullptr, "and closes them");

    ride.tap(SDL_SCANCODE_ESCAPE);
    ride.go(0);
    f1();
    expect(isOpen(), "from the pause menu");
    f1();
    expect(ride.screen.menu() != nullptr && !isOpen(), "and back to it");
    ride.tap(SDL_SCANCODE_ESCAPE);
    ride.go(0);
    expect(ride.screen.menu() == nullptr, "which closes as ever");

    for (const bool with_key : {true, false}) {
        with_key ? f1() : back(pad);
    }
    expect(ride.screen.menu() == nullptr, "either closes what the other has opened");

    // Whoever steers while he opens them changes nothing with that.
    const auto steer = [&](float push) {
        SDL_SetJoystickVirtualAxis(SDL_GetGamepadJoystick(SDL_GetGamepadFromID(pad.id)), SDL_GAMEPAD_AXIS_LEFTX, static_cast<Sint16>(push * SDL_JOYSTICK_AXIS_MAX));
        SDL_UpdateGamepads();
        ride.axis(pad.id, SDL_GAMEPAD_AXIS_LEFTX, push);
        ride.go(0);
    };
    const bool opens_launcher = ride.settings.open_launcher;
    steer(1);
    back(pad);
    steer(0.95f);
    steer(0.8f);
    expect(isOpen() && ride.settings.open_launcher == opens_launcher, "a stick that is still pushed from steering chooses nothing there");
    steer(0);
    steer(opens_launcher ? -1.0f : 1.0f);
    expect(ride.settings.open_launcher != opens_launcher, "the next push does");
    steer(0);
    steer(opens_launcher ? 1.0f : -1.0f);
    steer(0);
    back(pad);
    expect(ride.screen.menu() == nullptr && ride.settings.open_launcher == opens_launcher, "and back");

    ride.race.stage = [](World& world) { world.race.phase = RacePhase::OVER; };
    ride.go(1);
    expect(ride.screen.hasEnded() && ride.screen.menu() != nullptr && !ride.screen.isDone(), "the race is over, and its end shows");
}

// Hard hits all the time: only the gamepad that somebody rides with may shake.
void testRumble(Drawing& drawing, const std::string& folder) {
    FakeGamepad first, second;
    constexpr double SOME_STEPS = 0.2;
    // By itself a gamepad stops after a quarter of a second, so what is stopped has to be so sooner.
    const auto stops = [&](const FakeGamepad& pad, const auto& act) {
        const bool was_shaking = pad.is_shaking;
        const Uint64 before = SDL_GetTicks();
        act();
        const Uint64 taken = SDL_GetTicks() - before;
        std::printf("      %s, %s after %llu ms\n", was_shaking ? "shaking" : "still", pad.is_shaking ? "shaking" : "still", taken);
        return was_shaking && !pad.is_shaking && taken < 200;
    };
    {
        Hands ride(drawing, choose("base:track_milk_run"), folder);
        ride.race.has_hits = true;
        const auto shake = [&] {
            ride.button(first.id, SDL_GAMEPAD_BUTTON_DPAD_UP, true);
            ride.button(first.id, SDL_GAMEPAD_BUTTON_DPAD_UP, false);
            ride.go(SOME_STEPS);
        };
        ride.key(SDL_SCANCODE_W, true);
        ride.axis(first.id, SDL_GAMEPAD_AXIS_LEFTX, 0.2f);
        ride.go(SOME_STEPS);
        expect(!first.is_shaking && !second.is_shaking, "no gamepad shakes while the player rides with the keys");
        shake();
        expect(first.is_shaking && !second.is_shaking, "the one that he takes shakes, the other doesn't");
        expect(stops(first, [&] { ride.key(SDL_SCANCODE_A, true); ride.go(0); }), "back at the keys it stops at once");
        ride.go(SOME_STEPS);
        expect(!first.is_shaking, "and stays still");

        const RideEvent hard_hit = ride.race.hit;
        for (const RideEventKind kind : {RideEventKind::BLOW, RideEventKind::STUNNED, RideEventKind::BLINDED, RideEventKind::BIKE_KICKED, RideEventKind::WHEEL_JAMMED}) {
            ride.race.hit = {.kind = kind};
            shake();
            expect(stops(first, [&] { ride.key(SDL_SCANCODE_A, true); ride.go(0); }), "blows are felt too");
            ride.key(SDL_SCANCODE_A, false);
        }
        ride.race.hit = {.kind = RideEventKind::ATTACK_SWING};
        ride.go(SOME_STEPS);
        first.is_shaking = false;
        shake();
        expect(!first.is_shaking, "a swing of one's own isn't");
        ride.race.hit = hard_hit;

        shake();
        expect(stops(first, [&] { ride.button(first.id, SDL_GAMEPAD_BUTTON_START, true); ride.go(0); }) && ride.screen.menu() != nullptr, "it stops with a pause");
        ride.button(first.id, SDL_GAMEPAD_BUTTON_START, true);
        ride.go(SOME_STEPS);
        expect(first.is_shaking && ride.screen.menu() == nullptr, "and goes on after it");
        ride.settings.background_input = false;
        if (SDL_GetKeyboardFocus() == nullptr) {  // always on the hidden desktop
            expect(stops(first, [&] { ride.go(0); }), "it stops when another program has the keyboard");
        }
        ride.settings.background_input = true;
        ride.go(SOME_STEPS);
        expect(first.is_shaking, "unless gamepads work in the background");
        ride.race.stage = [](World& world) { world.race.phase = RacePhase::OVER; };
        ride.go(SOME_STEPS);
        expect(!first.is_shaking && ride.screen.isRaceOver(), "it is still once the race is over");
    }
    {
        Hands ride(drawing, choose("base:track_milk_run"), folder);
        const auto unplug = [&](const FakeGamepad& pad) {
            SDL_Event event = {};
            event.type = SDL_EVENT_GAMEPAD_REMOVED;
            event.gdevice.which = pad.id;
            ride.send(event);
            SDL_OpenGamepad(pad.id);  // the race has closed it
            ride.go(0);
        };
        ride.button(first.id, SDL_GAMEPAD_BUTTON_SOUTH, true);
        ride.go(0);
        unplug(second);
        expect(ride.screen.menu() == nullptr, "the race goes on without a gamepad that nobody rides with");
        unplug(first);
        expect(ride.screen.menu() != nullptr, "and waits for the player whose gamepad is gone");
    }
    {
        RaceChoices choices = choose("base:track_milk_run", 2);
        choices.players[1].device = first.device();
        auto ride = std::make_unique<Hands>(drawing, choices, folder);
        ride->race.has_hits = true;
        ride->go(SOME_STEPS);
        ride->key(SDL_SCANCODE_W, true);
        ride->key(SDL_SCANCODE_UP, true);
        ride->go(SOME_STEPS);
        expect(first.is_shaking && !second.is_shaking, "the first player's keys don't stop the second one's gamepad");
        ride.reset();
        expect(!first.is_shaking, "it stops when they leave");
    }
    {
        RaceChoices choices = choose("base:track_milk_run", 2);
        choices.players[0].device = first.device();
        choices.players[1].device = second.device();
        Controls controls = n64Controls();
        controls.players[0].rumble = RUMBLE_LIGHT;
        Hands ride(drawing, choices, folder, 60, {}, controls);
        ride.race.has_hits = true;
        ride.go(SOME_STEPS);
        std::printf("      light %d, full %d\n", first.strength, second.strength);
        expect(first.is_shaking && second.is_shaking && first.strength > 0 && first.strength < second.strength && second.strength == 0xC000,
               "each gamepad shakes as strongly as its player wants, and Full is as strong as ever");

        // In the menu.
        ride.race.has_hits = false;
        ride.go(0.6);
        SDL_Delay(300);
        ride.button(first.id, SDL_GAMEPAD_BUTTON_START, true);
        ride.go(0);
        expect(!first.is_shaking && !second.is_shaking, "both are still again");
        ride.clickRow("main.options");
        ride.clickRow("race.pause.settings");
        SettingsMenu& menu = ride.screen.menu()->settingsMenu();
        const auto choose_rumble = [&](int player, int rumble) {
            ride.click(menu.tabRect(TAB_CONTROLS));
            ride.click(menu.playerTabs().tabRect(player));
            const int row = menu.findRow(langText("settings.controls.rumble"));
            ride.click(menu.choiceRectsOf(menu.row(row), row)[static_cast<std::size_t>(rumble)]);
        };
        first.strength = 0;
        choose_rumble(1, RUMBLE_MEDIUM);
        SDL_Delay(RUMBLE_MS + 50);
        ride.go(0);  // it has ended by now, as on a slow disk
        expect(second.strength == rumbleStrength(RUMBLE_MEDIUM) && second.strength < 0xC000 && first.strength == 0, "choosing a strength is felt, but only by its player");
        choose_rumble(1, RUMBLE_OFF);
        expect(!second.is_shaking, "Off is felt too");

        // The other one's button, although the first one has opened the menu.
        const int find = menu.findRow(langText("settings.controls.find_device"));
        ride.click(menu.rowRect(find));
        ride.button(second.id, SDL_GAMEPAD_BUTTON_NORTH, true);
        expect(!menu.isListening() && ride.choices.players[1].device == second.device(), "a player shows which gamepad he wants by pressing a button");

        // He is removed for the next race, but rides on in this one.
        ride.click(menu.tabRect(TAB_CONTROLS));
        ride.click(menu.playerTabs().crossRect(1));
        menu.close();
        ride.button(first.id, SDL_GAMEPAD_BUTTON_START, true);
        ride.race.has_hits = true;
        second.strength = 0;
        ride.go(SOME_STEPS);
        expect(first.strength == rumbleStrength(RUMBLE_LIGHT) && second.strength == 0, "in the race each keeps his strength, and Off is none, also for a player who was removed meanwhile");
    }
    SDL_PumpEvents();
    SDL_FlushEvents(SDL_EVENT_JOYSTICK_AXIS_MOTION, SDL_EVENT_GAMEPAD_STEAM_HANDLE_UPDATED);
}

// Looking round while riding: pictures for us, and the race doesn't notice.
void testStickCamera(Drawing& drawing, const std::string& folder) {
    const FakeGamepad pad;
    Controls controls = n64Controls();
    controls.players[0].right_stick = RIGHT_STICK_CAMERA;
    std::vector<Vec3f> places[2];
    int different_pictures = 0;
    for (const bool looks : {false, true}) {
        RaceChoices choices = choose("base:track_bridge_toll");
        choices.players[0].device = pad.device();
        choices.vehicles_per_km = 10;
        Hands ride(drawing, choices, folder, 60, {}, controls);
        ride.race.hands = [&](const Rider& rider, std::size_t) { return roadInput(ride.race.world(), rider, 0); };
        ride.go(9);
        const Picture usual = ride.look(1280, 720);
        const auto push = [&](float x, float y, double seconds, const char* name) {
            ride.axis(pad.id, SDL_GAMEPAD_AXIS_RIGHTX, looks ? x : 0);
            ride.axis(pad.id, SDL_GAMEPAD_AXIS_RIGHTY, looks ? y : 0);
            ride.go(seconds);
            places[looks].push_back(ride.race.world().riders.find(ride.race.ownRiders()[0])->machine.body.pos);
            const Picture picture = ride.look(1280, 720);
            different_pictures += looks && picture.pixels != usual.pixels ? 1 : 0;
            if (looks) {
                savePicture(picture, std::format("{}/stick_{}.ppm", folder, name));
            }
        };
        push(1, 0, 0.5, "right");
        push(1, 0, 0.5, "front");
        push(0, 1, 0.5, "front_above");
        push(1, 0, 0.5, "left");
        push(0, -1, 1, "left_low");
        push(0, 0, 1, "let_go");
        push(0, 0, 3, "back");
    }
    bool is_same = places[0].size() == places[1].size();
    for (std::size_t i = 0; is_same && i < places[0].size(); i++) {
        is_same = RR_vec3Distance(places[0][i], places[1][i]) == 0;
    }
    expect(is_same && different_pictures > 0, "the camera turns with the right stick, and the race goes on in the same way");
    {
        RaceChoices choices = choose("base:track_bridge_toll");
        choices.players[0].device = pad.device();
        Hands ride(drawing, choices, folder, 60, {}, controls);
        ride.waitForStart();
        const auto press = [&](SDL_GamepadButton button) {
            ride.button(pad.id, button, true);
            ride.go(0.3);
            const bool is_wheelie = ride.rider().buttons_before.has(RideButton::WHEELIE);
            ride.button(pad.id, button, false);
            ride.go(0.1);
            return is_wheelie;
        };
        press(SDL_GAMEPAD_BUTTON_START);
        expect(ride.screen.menu() != nullptr, "the pause menu is open");
        const bool is_wheelie = press(SDL_GAMEPAD_BUTTON_SOUTH);
        expect(ride.screen.menu() == nullptr && !is_wheelie, "A goes on with the race, but makes no wheelie");
        expect(press(SDL_GAMEPAD_BUTTON_SOUTH), "the next A does");
    }
    SDL_PumpEvents();
    SDL_FlushEvents(SDL_EVENT_JOYSTICK_AXIS_MOTION, SDL_EVENT_GAMEPAD_STEAM_HANDLE_UPDATED);
}

// One lamp in the dark, from near and far: what its halo adds to the picture, in the N64's pixels.
void testHalo(Drawing& drawing) {
    constexpr int WIDTH = 320, HEIGHT = 240;
    const ImageId image = drawing.renderer->addImage(WIDTH, HEIGHT);
    struct Seen {
        int width = 0, height = 0;
        int brightest = 0;
    };
    const auto haloOf = [&](float distance, float size, const std::function<void(Scene&, Light&)>& change = {}, int samples = 4) {
        Picture pictures[2];
        for (const bool is_on : {false, true}) {
            RenderSettings settings = renderSettings(Hands::startSettings());
            settings.has_halos = is_on;
            settings.anti_aliasing = samples;
            settings.draw_distance = DrawDistance::NO_LIMIT;
            drawing.renderer->setSettings(settings);
            Scene scene;
            scene.sunlight = sunlightAt(-24);
            Light lamp = lightOf({.kind = LightKind::GLOW, .position = {}, .halo = size}, {}, 1, false);
            lamp.position = {0, distance, 0};
            if (change) {
                change(scene, lamp);
            }
            scene.lights.push_back(lamp);
            Frame frame;
            frame.image = image;
            View view;
            view.scene = &scene;
            frame.views.push_back(view);
            expect(drawing.renderer->draw({&frame, 1}) == DrawResult::DRAWN, "a picture is drawn");
            pictures[is_on ? 1 : 0] = drawing.renderer->readImage(image);
        }
        Seen seen;
        int left = WIDTH, right = -1, top = HEIGHT, bottom = -1;
        for (int i = 0; i < WIDTH * HEIGHT; i++) {
            const int more = pictures[1].pixels[static_cast<std::size_t>(i) * 4] - pictures[0].pixels[static_cast<std::size_t>(i) * 4];
            seen.brightest = std::max(seen.brightest, more);
            if (more > 4) {
                left = std::min(left, i % WIDTH), right = std::max(right, i % WIDTH);
                top = std::min(top, i / WIDTH), bottom = std::max(bottom, i / WIDTH);
            }
        }
        seen.width = std::max(right - left + 1, 0), seen.height = std::max(bottom - top + 1, 0);
        return seen;
    };
    // A model between the lamp and the camera, and another one right behind the lamp.
    const auto wallAt = [&](float distance) {
        return [&drawing, distance](Scene& scene, Light&) {
            Instance wall;
            wall.model = drawing.uploaded.model(baseId(MODEL_AMBULANCE));
            wall.position = {0, distance, -1.5};
            scene.instances.push_back(wall);
        };
    };
    const Seen from_near = haloOf(10, 1), middle = haloOf(100, 1), from_far = haloOf(500, 1), large = haloOf(100, 3);
    std::printf("      halo at 10 m %dx%d, 100 m %dx%d by %d, 500 m %dx%d by %d, three times as large %dx%d\n", from_near.width, from_near.height, middle.width, middle.height, middle.brightest, from_far.width, from_far.height,
                from_far.brightest, large.width, large.height);
    expect(from_near.brightest == 0, "a lamp near the camera looks as without halos");
    expect(middle.brightest > 60 && middle.width >= 8 && std::abs(middle.width - middle.height) <= 1, "100 m away it has a round halo");
    expect(from_far.brightest > 60 && from_far.width >= 5 && from_far.width <= middle.width, "which is still there at 500 m, where the lamp is smaller than a pixel");
    expect(large.width > 2 * middle.width, "a light can have a larger one");
    expect(haloOf(100, 0).brightest == 0, "or none");
    expect(haloOf(5000, 1).brightest == 0, "very far away it is gone");
    for (const int samples : {0, 4}) {
        expect(haloOf(100, 1, wallAt(60), samples).brightest == 0, "what stands before the lamp hides its halo");
        expect(haloOf(100, 1, wallAt(120), samples).brightest > 60, "what stands behind it doesn't");
    }
    const int in_fog = haloOf(100, 1, [](Scene& scene, Light&) { scene.fog.thickness = 0.9f; }).brightest;
    expect(in_fog < middle.brightest / 2, "fog hides it");
    const auto shiningTo = [&](float y) {
        return haloOf(100, 1, [y](Scene&, Light& lamp) {
            lamp.halo_around = false;
            lamp.direction = {0, y, 0};
        });
    };
    expect(shiningTo(-1).brightest > 60 && shiningTo(1).brightest == 0, "a head lamp has none for whoever is behind it");
    drawing.renderer->remove(image);
}

// The blinkers of the police and of the ambulance are found in their pictures, and halos in the files of the objects.
void testBlinkers(Drawing& drawing, const std::string& folder) {
    for (const ModelNumber number : {MODEL_CAR_POLICE, MODEL_AMBULANCE, MODEL_BIKE_POLICE, MODEL_BIKE_POLICE_SPORT, MODEL_BIKE_POLICE_SCOOTER, MODEL_BIKE_POLICE_CITY, MODEL_BIKE_POLICE_CRUISER}) {
        const Model& model = *drawing.assets.models.find(baseId(number));
        std::vector<ObjectLight> lights = usualLights(baseId(number), model, drawing.assets.textures);
        expect(lights.size() + 10 <= MOST_OBJECT_LIGHTS, "there is room for lights of one's own");
        const RunningLights running(lights, model, drawing.assets.textures);
        std::erase_if(lights, [](const ObjectLight& light) { return light.kind != LightKind::BLINKER; });
        for (const ObjectLight& light : lights) {
            std::printf("      %s blinks at %.2f %.2f %.2f, color %d %d %d\n", baseId(number).text().c_str(), light.position.x, light.position.y, light.position.z, light.color.red, light.color.green, light.color.blue);
        }
        bool is_red_seen = false, is_blue_seen = false, are_both_seen = false;
        for (int i = 0; i < 60; i++) {
            bool red = false, blue = false;
            for (const ObjectLight& light : running.at(0.001 + i * 0.05)) {
                red |= light.kind == LightKind::BLINKER && light.color.red > 200 && light.color.blue < 100;
                blue |= light.kind == LightKind::BLINKER && light.color.blue > 200 && light.color.red < 100;
            }
            is_red_seen |= red, is_blue_seen |= blue, are_both_seen |= red && blue;
        }
        expect(is_red_seen && !are_both_seen && is_blue_seen == (number != MODEL_AMBULANCE), "red and blue in turns, as in the picture");
    }
    expect(usualLights(baseId(MODEL_CAR_TAXI), *drawing.assets.models.find(baseId(MODEL_CAR_TAXI)), drawing.assets.textures).size() == 4, "a taxi has none");

    const std::string objects = folder + "/halo_objects";
    fs::remove_all(objects);
    const TextId taxi = baseId(MODEL_CAR_TAXI);
    useObjectFiles(drawing.assets, objects);
    const std::vector<ObjectLight> own = drawing.assets.object_lights.at(taxi);
    expect(std::ranges::all_of(own, [](const ObjectLight& light) { return light.halo == 1; }), "a lamp has the usual halo");
    std::vector<ObjectLight> changed = own;
    changed[0].halo = 3;
    changed[1].halo = 0;
    changed[2].glow = 0;  // with the usual halo, though a file without one means none
    changed.push_back({LightKind::BLINKER, {0, 0, 1.5f}, 1, 0, {0, 0, 255}, 2});
    expect(saveObjectLook(objects, taxi, changed, false), "they are saved");
    useObjectFiles(drawing.assets, objects);
    const std::vector<ObjectLight>& read = drawing.assets.object_lights.at(taxi);
    expect(read.size() == 5 && read[0].halo == 3 && read[1].halo == 0 && read[2].halo == 1 && read[2].glow == 0 && read[3].halo == 1 && read[4].halo == 2 && read[4].kind == LightKind::BLINKER, "with their halos");
    std::string error;
    const Json old = parseJson(R"({ "lights": { "glow": [[0, 0, 1], [0, 0, 2, 3, 90, "#ff0000"], [0, 0, 3, 0]] } })", error).value_or(Json());
    const std::vector<ObjectLight> from_old = lightsIn(old, "old");
    expect(from_old.size() == 3 && from_old[0].halo == 1 && from_old[1].halo == 1 && from_old[1].glow == 3 && from_old[2].halo == 0, "a file from before has the usual ones, and none where nothing glows");
    // The police car's file from before knows no blinkers.
    fs::create_directories(objects);
    std::ofstream(objects + "/car_police.json") << R"({ "lights": { "tail": [[-2, 0, 0.8]] } })";
    useObjectFiles(drawing.assets, objects);
    const std::vector<ObjectLight>& police = drawing.assets.object_lights.at(baseId(MODEL_CAR_POLICE));
    expect(std::ranges::count(police, LightKind::BLINKER, &ObjectLight::kind) == 2 && std::ranges::count(police, LightKind::TAIL, &ObjectLight::kind) == 1, "an old file of the police car gets its blinkers");
    fs::remove_all(objects);
    useObjectFiles(drawing.assets, objects);
}

// What a race shows, from anywhere and without the letters on it.
Picture lookFrom(Drawing& drawing, Hands& ride, const Vec3f& eye, const Vec3f& target) {
    const ImageId image = drawing.renderer->addImage(1280, 720);
    Frame frame = ride.screen.frame(0, 1280, 720);
    frame.window = {};
    frame.image = image;
    frame.overlay = nullptr;
    frame.views.resize(1);
    View& view = frame.views[0];
    view.left = view.top = 0, view.right = view.bottom = 1;
    view.camera.eye = {eye.x, eye.y, eye.z};
    view.camera.forward = RR_vec3Sub(target, eye);
    view.camera.up = {0, 0, 1};
    expect(drawing.renderer->draw({&frame, 1}) == DrawResult::DRAWN, "a picture is drawn");
    Picture picture = drawing.renderer->readImage(image);
    drawing.renderer->remove(image);
    return picture;
}

// High above the ground, as in the World Editor: the shadow map doesn't reach down there, which must not make all of it dark.
void testShadowsFromHigh(Drawing& drawing, const std::string& folder) {
    RaceChoices choices = choose("base:track_milk_run");
    choices.computer_riders.count = 0;
    choices.vehicles_per_km = 0;
    Hands ride(drawing, choices, folder);
    ride.settings.has_sunlight = true;
    ride.settings.draw_distance = 2;
    ride.waitForStart();
    const Vec3f at = ride.rider().machine.body.pos;
    for (const float sun : {45.0f, 10.0f, -24.0f}) {
        const_cast<World&>(ride.world()).sky.sun_height = sun;
        for (const float height : {100.0f, 300.0f, 700.0f}) {
            Picture pictures[2];
            for (const bool is_on : {false, true}) {
                ride.settings.has_shadows = is_on;
                drawing.renderer->setSettings(renderSettings(ride.settings));
                ride.go(0);
                pictures[is_on ? 1 : 0] = lookFrom(drawing, ride, {at.x, at.y, at.z + height}, {at.x + height * 0.5f, at.y, at.z});
            }
            savePicture(pictures[1], std::format("{}/high_{}_{}.ppm", folder, sun, height));
            std::size_t darker = 0;
            for (std::size_t i = 0; i < pictures[0].pixels.size(); i += 4) {
                darker += pictures[1].pixels[i + 1] + 3 < pictures[0].pixels[i + 1] ? 1 : 0;
            }
            const double part = 400.0 * static_cast<double>(darker) / static_cast<double>(pictures[0].pixels.size());
            std::printf("      sun at %.0f degrees, %.0f m up: %.2f %% in the shadow\n", sun, height, part);
            expect(height < 700 || part < 0.5, "no giant shadow lies on the ground far below the camera");
        }
    }
}

// The same view with halos and without, in pictures to look at.
std::array<Picture, 2> lookAtHalos(Drawing& drawing, Hands& ride, const std::string& path, const Vec3f& eye, const Vec3f& target) {
    std::array<Picture, 2> pictures;
    for (const bool is_on : {false, true}) {
        ride.settings.has_halos = is_on;
        drawing.renderer->setSettings(renderSettings(ride.settings));
        ride.go(0);
        pictures[is_on ? 1 : 0] = lookFrom(drawing, ride, eye, target);
        savePicture(pictures[is_on ? 1 : 0], std::format("{}_{}.ppm", path, is_on ? "on" : "off"));
    }
    return pictures;
}

// As an older version has written the files: without blinkers and halos.
void useOldObjectFiles(Drawing& drawing, const std::string& objects) {
    fs::remove_all(objects);
    useObjectFiles(drawing.assets, objects);
    for (const auto& entry : fs::directory_iterator(objects)) {
        std::stringstream text;
        text << std::ifstream(entry.path()).rdbuf();
        std::string error;
        Json json = parseJson(text.str(), error).value_or(Json());
        for (auto& [name, value] : std::get<Json::Object>(json.value)) {
            if (name == "lights") {
                std::erase_if(std::get<Json::Object>(value.value), [](const auto& list) { return list.first == "blinker"; });
            }
        }
        std::ofstream(entry.path()) << writeJson(json);
    }
    useObjectFiles(drawing.assets, objects);
}

// The police from near and far, by day and at night, on a road where nobody has switched a light on, and an ordinary bike with its lights on.
void testPoliceHalos(Drawing& drawing, const std::string& folder) {
    useOldObjectFiles(drawing, folder + "/old_objects");
    RaceChoices choices = choose("base:track_milk_run", 3);
    choices.computer_riders.count = 0;
    choices.vehicles_per_km = 0;
    choices.players[0].bike = idOf("base:bike_police");
    choices.players[1].bike = idOf("base:bike_police_sport");
    choices.players[2].bike = idOf("base:bike_dumoto_500");
    Hands ride(drawing, choices, folder);
    ride.settings.aspect_ratio = 1;
    ride.settings.draw_distance = 1;
    ride.waitForStart();
    World& world = const_cast<World&>(ride.world());
    world.road_lights = {false, false, false};
    for (auto [id, rider] : world.riders) {
        rider.has_lights = false;
    }
    int police_car = 0;
    while (vehicleModels(drawing.assets.world)[static_cast<std::size_t>(police_car)].kind != VehicleKind::POLICE_CAR) {
        police_car++;
    }
    const VehicleId car = addVehicle(world, *world.content.tracks.find(choices.track)->path, police_car, trackPosOf(world, ride.rider()).dist + 60, 1);
    ride.go(0.1);
    const auto lookAt = [&](const std::string& name, const Vec3f& place, const Vec3f& ahead, float distance) {
        const Vec3f back = {place.x - ahead.x * distance, place.y - ahead.y * distance, place.z + 1.5f + distance * 0.04f};
        return lookAtHalos(drawing, ride, folder + "/halo_" + name, back, {place.x, place.y, place.z + 1});
    };
    for (const float sun : {-24.0f, 45.0f}) {
        const char* const time = sun > 0 ? "day" : "night";
        world.sky.sun_height = sun;
        ride.go(0.1);
        for (const float distance : {6.0f, 14.0f, 25.0f, 40.0f, 60.0f, 120.0f, 250.0f}) {
            // Until its red ones or its blue ones shine; the pictures of both are as bright.
            const Vehicle& cop = *world.vehicles.find(car);
            const auto [off, on] = lookAt(std::format("car_{}_{:03.0f}", time, distance), cop.body.pos, cop.body.axes.x, distance);
            expect(off.pixels != on.pixels, "a police car glows at every distance, though nobody has switched a light on");
            for (std::size_t i = 0; i < 2; i++) {
                const Body& bike = world.riders.find(ride.race.ownRiders()[i])->machine.body;
                const auto [bike_off, bike_on] = lookAt(std::format("{}_{}_{:03.0f}", i == 0 ? "bike" : "sport", time, distance), bike.pos, bike.axes.x, distance);
                expect(bike_off.pixels != bike_on.pixels, "and so do police bikes");
            }
            ride.go(0.13);
        }
    }
    // Among other cars with their lights on.
    world.sky.sun_height = -24;
    world.road_lights.vehicles = true;
    for (const float ahead : {40.0f, 52.0f, 74.0f, 90.0f}) {
        addVehicle(world, *world.content.tracks.find(choices.track)->path, 0, trackPosOf(world, ride.rider()).dist + ahead, 1);
    }
    for (const float distance : {60.0f, 150.0f, 300.0f}) {
        ride.go(0.2);
        const Vehicle& cop = *world.vehicles.find(car);
        lookAt(std::format("traffic_{:03.0f}", distance), cop.body.pos, cop.body.axes.x, distance);
    }
    Rider& rider = *world.riders.find(ride.race.ownRiders()[2]);
    for (std::size_t i = 0; i < 2; i++) {
        world.riders.find(ride.race.ownRiders()[i])->bike = rider.bike;
    }
    removeVehicle(world, car);
    world.road_lights.vehicles = false;
    rider.has_lights = true;
    ride.go(0.1);
    for (const float distance : {6.0f, 40.0f, 120.0f}) {
        lookAt(std::format("ordinary_{:03.0f}", distance), rider.machine.body.pos, rider.machine.body.axes.x, distance);
        const Vec3f &place = rider.machine.body.pos, &ahead = rider.machine.body.axes.x;
        Picture pictures[2];
        for (const bool is_on : {false, true}) {
            ride.settings.has_halos = is_on;
            drawing.renderer->setSettings(renderSettings(ride.settings));
            pictures[is_on ? 1 : 0] = lookFrom(drawing, ride, RR_vec3Sub(place, RR_vec3Scale(ahead, distance)), place);
        }
        expect(pictures[0].pixels == pictures[1].pixels, "an ordinary bike looks as without halos");
    }
    // Far from the camera its lamps are gone, but not a police bike's blinkers.
    Rider& police = *world.riders.find(ride.race.ownRiders()[1]);
    police.bike = idOf("base:bike_police_sport");
    police.has_lights = true;
    for (const float distance : {150.0f, 400.0f}) {
        for (Rider* const moved : {&rider, &police}) {
            moved->machine.body.pos = RR_vec3Add(ride.rider().machine.body.pos, {distance, 0, 0});
        }
        ride.go(0.1);
        const std::vector<Light>& lights = ride.screen.frame(0, 1280, 720).views[0].only_here->lights;
        const auto far_away = [&](const Light& light) { return std::abs(static_cast<float>(light.position.x) - ride.rider().machine.body.pos.x - distance) < 20; };
        const auto lamps = std::ranges::count_if(lights, [&](const Light& light) { return far_away(light) && light.halo <= 0; });
        const auto blinkers = std::ranges::count_if(lights, [&](const Light& light) { return far_away(light) && light.halo > 0; });
        std::printf("      %.0f m away: %d lamps, %d blinkers\n", distance, static_cast<int>(lamps), static_cast<int>(blinkers));
        expect((lamps > 0) == (distance < 250) && blinkers > 0, "bikes' lamps are seen as far as before, blinkers further");
    }
}

// A street with its lamps and its windows, its traffic lights, and the skyline.
void testStreetHalos(Drawing& drawing, const std::string& folder) {
    RaceChoices choices = choose(litTrack(drawing).c_str(), 1);
    choices.computer_riders.count = 0;
    choices.vehicles_per_km = 20;
    Hands ride(drawing, choices, folder);
    ride.settings.aspect_ratio = 1;
    ride.settings.draw_distance = 2;
    ride.race.hands = [&](const Rider& rider, std::size_t) { return roadInput(ride.world(), rider, 0); };
    ride.waitForStart();
    ride.go(6);
    World& world = const_cast<World&>(ride.world());
    world.road_lights = {true, true, true};
    world.signals.setAll(LightKind::RED, true);
    const Body& bike = ride.rider().machine.body;
    for (const float sun : {-24.0f, 45.0f}) {
        const char* const time = sun > 0 ? "day" : "night";
        world.sky.sun_height = sun;
        ride.go(0.1);
        const Vec3f at = bike.pos, way = bike.axes.x;
        for (int i = 0; i < 4; i++) {
            const float angle = static_cast<float>(i) * PI / 2;
            const Vec3f to = {way.x * std::cos(angle) - way.y * std::sin(angle), way.x * std::sin(angle) + way.y * std::cos(angle), 0};
            lookAtHalos(drawing, ride, std::format("{}/halo_street_{}{}", folder, time, i), {at.x, at.y, at.z + 3}, {at.x + to.x * 10, at.y + to.y * 10, at.z + 3.5f});
            lookAtHalos(drawing, ride, std::format("{}/halo_skyline_{}{}", folder, time, i), {at.x, at.y, at.z + 45}, {at.x + to.x * 10, at.y + to.y * 10, at.z + 43.5f});
        }
        if (sun < 0) {
            // Slowly past the skyline: the glow of the windows neither flickers nor swims.
            std::vector<double> sums;
            for (int i = 0; i < 12; i++) {
                const float aside = static_cast<float>(i) * 0.15f;
                std::array<double, 2> light = {};
                for (const bool is_on : {false, true}) {
                    ride.settings.has_halos = is_on;
                    drawing.renderer->setSettings(renderSettings(ride.settings));
                    const Vec3f eye = {at.x - way.y * aside, at.y + way.x * aside, at.z + 45};
                    for (const std::uint8_t value : lookFrom(drawing, ride, eye, {eye.x + way.x * 10, eye.y + way.y * 10, eye.z - 1.5f}).pixels) {
                        light[is_on ? 1 : 0] += value;
                    }
                }
                sums.push_back(light[1] - light[0]);
            }
            const auto [least, most] = std::ranges::minmax(sums);
            std::printf("      the light of all halos changes by %.1f %% while one moves by 1.8 m\n", (most / least - 1) * 100);
            expect(least > 0 && most < least * 1.1, "halos and the glow of windows are steady");
        }
        // A traffic light on an arm shines along its y axis.
        const auto is_light = [&](const StandingThing& thing) { return thing.model == baseId(MODEL_TRAFFIC_LIGHT_ARM) && std::hypot(thing.position.x - at.x, thing.position.y - at.y) < 600; };
        const std::vector<StandingThing>& things = world.content.things->standing;
        const auto light = std::ranges::find_if(things, is_light);
        expect(light != things.end(), "there is a traffic light");
        for (const float distance : {15.0f, 45.0f, 120.0f}) {
            const Vec3f lamp = RR_vec3Add(light->position, RR_quatRotate(light->rotation, {6, 0, 7})), aside = RR_quatRotate(light->rotation, {0, distance, -4});
            lookAtHalos(drawing, ride, std::format("{}/halo_traffic_{}_{:03.0f}", folder, time, distance), RR_vec3Add(lamp, aside), lamp);
        }
    }
}

// The same race with blinking lights, once more with them, and with frozen ones.
void testPoliceLights(Drawing& drawing, const std::string& folder) {
    int differences = 0;
    for (const char* bike : {"base:bike_police_scooter", "base:bike_police_city", "base:bike_police", "base:bike_police_cruiser", "base:bike_police_sport"}) {
        std::vector<Picture> seen[3];
        for (int race = 0; race < 3; race++) {
            RaceChoices choices = choose("base:track_milk_run");
            choices.players[0].bike = idOf(bike);
            Hands ride(drawing, choices, folder);
            ride.settings.bugs.set(OriginalBug::POLICE_LIGHTS_FROZEN, race == 2);
            ride.waitForStart();
            for (int i = 0; i < 8; i++) {
                ride.go(0.15);
                seen[race].push_back(ride.look(640, 480));
            }
        }
        int different = 0;
        bool is_repeatable = true;
        for (std::size_t i = 0; i < seen[0].size(); i++) {
            is_repeatable = is_repeatable && seen[0][i].pixels == seen[1][i].pixels;
            different += seen[0][i].pixels != seen[2][i].pixels;
        }
        expect(is_repeatable, "the same race gives the same pictures");
        std::printf("      %s: %d of 8 pictures differ with frozen lights\n", bike, different);
        differences += different;
    }
    expect(differences > 0, "police lights blink in a race, and the setting freezes them");
}

void testTracks(Drawing& drawing, const std::string& folder) {
    const char* const TRACKS[] = {"base:track_hard_way", "base:track_that_dam_race", "base:track_marathon", "base:track_pretty_blue", "base:track_low_earth_orbit"};
    const char* const CIRCUITS[] = {"base:track_double_eight", "base:track_sewers", "base:track_figure_eight", "base:track_gravel_pit"};
    const auto try_track = [&](const char* track, GameMode mode) {
        Hands ride(drawing, choose(track, 1, mode), folder, 30);
        ride.key(SDL_SCANCODE_W, true);
        ride.waitForStart();
        ride.go(3);
        expect(ride.speed() > 5 || ride.rider().machine.tumbling, (std::string("it rides on ") + track).c_str());
        ride.picture(std::string("track_") + (track + 11));
    };
    for (const char* track : TRACKS) {
        try_track(track, GameMode::THRASH);
    }
    for (const char* track : CIRCUITS) {
        try_track(track, GameMode::THREE_LAPS);
    }
}

// Those whom the computer brings: with names of their own, on the road, and there again after a restart.
void testComputerRiders(Drawing& drawing, const std::string& folder) {
    expect(RaceChoices().computer_riders.count == 10, "ten of the computer's riders, unless one chooses otherwise");
    for (const int count : {10, 50}) {
        RaceChoices choices = choose("base:track_milk_run");
        choices.computer_riders.count = count;
        Hands ride(drawing, choices, folder);
        ride.key(SDL_SCANCODE_W, true);
        ride.go(1);
        ride.picture(std::format("riders_{}_grid", count));
        ride.waitForStart();
        for (const int seconds : {4, 12, 20}) {
            ride.go(seconds == 4 ? 4 : 8);
            ride.picture(std::format("riders_{}_{}s", count, seconds));
        }
        std::set<std::string> names;
        int on_their_way = 0;
        for (const auto [id, rider] : ride.race.world().riders) {
            if (rider.control == RiderControl::COMPUTER) {
                names.insert(rider.name);
                on_their_way += trackPosOf(ride.race.world(), rider).dist > 200 ? 1 : 0;
            }
        }
        std::printf("      %d of them, %zu names, %d further than 200 m after 20 s\n", count, names.size(), on_their_way);
        expect(names.size() >= 10 && !names.contains("") && on_their_way == count, "all have names and get on");
        ride.race.restart();
        ride.go(0.2);
        expect(static_cast<int>(ride.race.world().riders.size()) == count + 1 && ride.race.world().step < 20, "after a restart as many again");
    }
}

// The player's own songs, from files of several kinds. `real` can have more, of any kind; it is only read.
void testOwnMusic(const std::string& folder, const std::string& rom_path) {
    namespace fs = std::filesystem;
    const fs::path place = fs::path(folder) / "own_music";
    fs::remove_all(place);
    fs::create_directories(place / "an album");
    std::vector<float> tone;
    for (int i = 0; i < Mixer::RATE; i++) {
        tone.push_back(std::sin(static_cast<float>(i) * 0.06f) * 0.5f);
        tone.push_back(0);
    }
    writeWav(place / "First Song.WAV", tone, 2);
    {
        // Frames of an .mp3 with nothing in them: 128 kbit/s, 44100 Hz, two channels.
        std::ofstream file(place / "an album/Second Song.mp3", std::ios::binary);
        std::string frame(417, '\0');
        frame.replace(0, 4, "\xFF\xFB\x90\x04", 4);
        for (int i = 0; i < 200; i++) {
            file << frame;
        }
    }
    std::ofstream(place / "broken.mp3") << "no music";
    std::ofstream(place / "readme.txt") << "no song";
    const std::vector<OwnSong> songs = songsIn(place);
    expect(songs.size() == 3, "songs are found, also in folders, and nothing else is one");
    expect(songsIn(place / "nothing").empty(), "a folder that isn't there has none");
    std::string problem;
    for (const OwnSong& song : songs) {
        const std::optional<Sound> sound = readOwnSong(song, problem);
        const double seconds = sound ? static_cast<double>(sound->recording->samples.size()) / sound->recording->rate : 0;
        std::printf("      %s: %.2f s %s\n", song.title.c_str(), seconds, sound ? "" : problem.c_str());
        expect(song.title == "First Song" ? std::abs(seconds - 1) < 0.01 && !sound->recording->right.empty() : song.title == "Second Song" ? std::abs(seconds - 5.2) < 0.2 : !sound, "it is as long as it should be");
    }

    GameSound sound(SoundDevice::NONE);
    sound.load(rom_path);
    sound.waitUntilLoaded();
    sound.useMusicFolder(place);
    sound.setMusicLevel(MusicLevel::MENU);
    Settings settings;
    Uint64 now = SDL_NS_PER_SECOND;
    const auto titlesOf = [&](SongChoice choice, int direction) {
        settings.songs = static_cast<int>(choice);
        std::set<std::string> titles;
        for (int i = 0; i < 60; i++) {
            for (int tries = 0; tries < 400 && (tries < 3 || sound.songTitle().empty()); tries++) {
                sound.update(settings, now += SDL_NS_PER_SECOND / 60);
                SDL_Delay(sound.songTitle().empty() ? 1 : 0);
            }
            titles.insert(sound.songTitle());
            sound.skipSong(direction);
        }
        for (const std::string& title : titles) {
            std::printf("      %s\n", title.c_str());
        }
        return titles;
    };
    while (sound.isLookingForSongs()) {
        sound.update(settings, now += SDL_NS_PER_SECOND / 60);
    }
    const std::set<std::string> own = {"First Song", "Second Song"};
    const std::set<std::string> game = titlesOf(SongChoice::GAME, 1), both = titlesOf(SongChoice::BOTH, 1), back = titlesOf(SongChoice::BOTH, -1);
    expect(game.size() > 1 && !game.contains("First Song") && !game.contains(""), "only the game's songs");
    expect(both.size() == game.size() + 2 && both == back, "both, forwards and backwards");
    expect(titlesOf(SongChoice::OWN, 1) == own, "only the player's");
    fs::remove_all(place);
}

// The music's volume by what is on the screen, as in the original.
void testSound(Drawing& drawing, const std::string& folder, const std::string& rom_path) {
    GameSound& sound = silentSound();
    sound.load(rom_path);
    sound.waitUntilLoaded();
    expect(sound.isLoaded(), "the ROM's sounds are there");
    {
        // On the first screen there is none, unless one chooses its volume there.
        GameSound first(SoundDevice::NONE);
        first.load(rom_path);
        first.waitUntilLoaded();
        Settings settings;
        Uint64 now = SDL_NS_PER_SECOND;
        const auto go = [&](std::optional<MusicLevel> tried) {
            first.tryMusic(tried);
            for (int i = 0; i < 90; i++) {
                first.update(settings, now += SDL_NS_PER_SECOND / 60);
            }
            return first.music().is_playing ? first.music().volume : -1;
        };
        first.setMusicLevel(MusicLevel::OFF);
        expect(go(std::nullopt) == -1, "nothing plays on the first screen");
        const float race = go(MusicLevel::RACE), menu = go(MusicLevel::MENU);
        expect(std::abs(race - 0.7f) < 0.001f && menu == 1, "but whoever chooses the volumes there hears them");
        expect(go(std::nullopt) == -1 && first.mixer().playingCount() == 0, "and then it fades out again");
        first.setMusicLevel(MusicLevel::INTRO);
        expect(go(std::nullopt) == 1 && currentSong(first.music())->id == baseId(SONG_1), "the menus still begin with the first song");
        // As the rap sheet does it, with each picture that it is open.
        for (int i = 0; i < 30; i++) {
            first.setMusicLevel(MusicLevel::OFF);
            first.muteMusic();
            first.fadeInMusic();
            first.update(settings, now += SDL_NS_PER_SECOND / 60);
            expect(first.music().volume == 0 || i > 0, "the rap sheet is silent at once");
        }
        expect(first.music().volume == 0 && first.music().is_playing, "and stays so");
        first.setMusicLevel(MusicLevel::MENU);
        expect(go(std::nullopt) == 1, "after it the music is back");
    }
    const FakeGamepad pad;
    RaceChoices choices = choose("base:track_milk_run");
    choices.players[0].device = pad.device();
    Hands ride(drawing, choices, folder);
    const auto volume = [&] { return sound.music().volume; };
    const auto start = [&] {
        ride.button(pad.id, SDL_GAMEPAD_BUTTON_START, true);
        ride.button(pad.id, SDL_GAMEPAD_BUTTON_START, false);
        ride.go(0);
    };
    const bool is_first = !sound.music().is_playing;  // else a race before this one was heard already, and other songs may have come
    ride.go(2);
    expect(sound.music().is_playing && (!is_first || currentSong(sound.music())->id == baseId(SONG_1)) && std::abs(volume() - 0.7f) < 0.001f, "in a race the music comes, 7 of 10 loud");
    ride.settings.music_volume_race = 4;
    ride.go(1);
    expect(std::abs(volume() - 0.4f) < 0.001f, "the player's volume counts at once");

    const SoundId siren = sound.play(SOUND_POLICE_BIKE_SIREN);
    ride.go(0.2);
    expect(sound.mixer().isPlaying(siren), "a sound goes on in the race");
    start();
    expect(ride.screen.menu() != nullptr && volume() == 0 && !sound.mixer().isPlaying(siren), "the pause menu is silent at once");
    ride.go(2);
    expect(volume() == 0, "and stays so");
    start();
    ride.go(0.2);
    const float on_its_way = volume();
    ride.go(1);
    expect(ride.screen.menu() == nullptr && on_its_way > 0 && on_its_way < 0.3f && std::abs(volume() - 0.4f) < 0.001f, "then the music fades in again");

    // Whoever chooses a volume hears it, although the pause is silent.
    start();
    ride.go(0.3);
    ride.tap(SETTINGS_KEY);
    ride.go(1);
    expect(volume() == 0, "in the settings it is still silent");
    const auto toAudio = [&] {
        SettingsMenu& menu = ride.screen.menu()->settingsMenu();
        while (menu.tab() != TAB_AUDIO) {
            ride.tap(SDL_SCANCODE_E);
        }
        return &menu;
    };
    const auto selectRow = [&](SettingsMenu& menu, const char* key) {
        while (menu.selectedRow() != menu.findRow(langText(key))) {
            ride.tap(SDL_SCANCODE_DOWN);
        }
        ride.go(1.5);
    };
    SettingsMenu& audio = *toAudio();
    ride.go(1.5);
    expect(std::abs(volume() - 0.4f) < 0.001f, "but not where its volume is chosen");
    selectRow(audio, "settings.audio.music_race");
    ride.tap(SDL_SCANCODE_RIGHT);
    ride.tap(SDL_SCANCODE_RIGHT);
    ride.go(1);
    expect(ride.settings.music_volume_race == 6 && std::abs(volume() - 0.6f) < 0.001f, "there each step is heard");
    ride.tap(SDL_SCANCODE_LEFT);
    ride.tap(SDL_SCANCODE_LEFT);
    selectRow(audio, "settings.audio.music_menu");
    expect(volume() == 1, "and that of the menus on its own row");
    ride.tap(SETTINGS_KEY);
    ride.go(0.1);
    expect(ride.screen.menu() != nullptr && volume() == 0, "back in the pause menu it is silent at once");
    start();
    ride.go(1.5);
    expect(ride.screen.menu() == nullptr && std::abs(volume() - 0.4f) < 0.001f, "and on the ride it is as he chose");
    ride.tap(SETTINGS_KEY);
    toAudio();
    ride.go(1);
    ride.tap(SETTINGS_KEY);
    ride.go(1);
    expect(ride.screen.menu() == nullptr && std::abs(volume() - 0.4f) < 0.001f, "also straight from the settings");

    // The original forgets it where the camera is moved.
    for (const bool has_bug : {true, false}) {
        ride.settings.bugs.set(OriginalBug::NO_MUSIC_AFTER_CAMERA, has_bug);
        start();
        ride.clickRow("main.options");
        ride.clickRow("race.pause.camera");
        start();
        ride.go(2);
        expect(ride.screen.menu() == nullptr && (volume() == 0) == has_bug, has_bug ? "paused away from the camera's page: no music, as in the original" : "without that bug it comes back");
    }
    ride.settings.bugs.set(OriginalBug::NO_MUSIC_AFTER_CAMERA, true);
    start();
    ride.clickRow("main.options");
    ride.clickRow("race.pause.camera");
    start();
    start();
    start();
    ride.go(1);
    expect(std::abs(volume() - 0.4f) < 0.001f, "pausing once more brings it back");

    ride.race.stage = [](World& world) { world.race.phase = RacePhase::OVER; };
    ride.go(3);
    expect(ride.screen.isRaceOver() && volume() == 1, "after the race it is as loud as in the menus");

    // What the speakers get, on the left and on the right.
    const auto loudest = [&] {
        std::vector<float> samples(static_cast<std::size_t>(Mixer::RATE) * 2);
        sound.mixer().render(samples.data(), Mixer::RATE);
        std::array<float, 2> result = {};
        for (std::size_t i = samples.size() / 2; i < samples.size(); i++) {
            result[i % 2] = std::max(result[i % 2], std::abs(samples[i]));
        }
        return result;
    };
    ride.go(0);
    const float full = loudest()[0];
    ride.settings.volume = 5;
    ride.go(0);
    const float half = loudest()[0];
    ride.settings.volume = 0;
    ride.go(0);
    const float none = loudest()[0];
    ride.settings.volume = VOLUME_MAX;
    std::printf("      the music at volume 10, 5 and 0: %.3f, %.3f, %.3f\n", full, half, none);
    expect(full > 0.1f && half < full / 2 && half > full / 8 && none == 0, "the master volume counts for everything");
    if (SDL_GetKeyboardFocus() == nullptr) {
        ride.settings.background_sound = false;
        ride.go(1);
        expect(loudest()[0] == 0 && volume() == 1 && sound.music().is_playing, "a song goes on while another window is in front, unheard");
        ride.settings.background_sound = true;
    }

    // Beside the bike, seen from the camera.
    ride.settings.music_volume_menu = 0;
    ride.go(2);
    const Camera camera = ride.screen.frame(0).views[0].camera;
    Vec2f ahead = RR_vec3ToVec2(camera.forward);
    RR_vec2Normalize(ahead);
    const Vec3f bike = ride.rider().machine.body.pos;
    sound.play(SOUND_POLICE_BIKE_SIREN, {.place = Vec3f{bike.x + ahead.y * 30, bike.y - ahead.x * 30, bike.z}});
    ride.go(0);
    const auto [left, right] = loudest();
    std::printf("      a siren on the right: %.3f left, %.3f right\n", left, right);
    expect(right > left * 2 && left > 0, "a sound comes from where it is, as the player sees it");
    sound.stopEffects();

    // SDL's dummy for the device.
    GameSound real(SoundDevice::REAL);
    Settings settings = Hands::startSettings();
    int wrong = 0;
    for (const auto& [setup, channels] : {std::pair(SpeakerSetup::STEREO, 2), std::pair(SpeakerSetup::HEADPHONES, 2), std::pair(SpeakerSetup::SURROUND_5_1, 6), std::pair(SpeakerSetup::SURROUND_7_1, 8)}) {
        settings.speaker_setup = static_cast<int>(setup);
        real.update(settings, SDL_GetTicksNS());
        wrong += !real.hasDevice() || real.mixer().channels() != channels;
    }
    settings.speaker_setup = static_cast<int>(SpeakerSetup::AUTO);
    real.update(settings, SDL_GetTicksNS());
    wrong += real.mixer().channels() != 2;  // as many as the dummy has by itself
    settings.speakers = "Headphones that were unplugged long ago";
    real.update(settings, SDL_GetTicksNS());
    expect(wrong == 0 && real.hasDevice(), "the chosen speakers count at once, and a device that is gone does no harm");
}

// A fight with four of the computer's riders all the way, with every weapon, between vehicles.
void beLively(Hands& ride) {
    ride.race.stage = [&ride](World& world) {
        constexpr int WEAPON_STEPS = 50, BESIDE = 4;
        constexpr float APART = 1.2f, HARDEST = 10, PART = 0.1f;
        const Body& body = world.riders.find(ride.race.ownRiders()[0])->machine.body;
        const int step = static_cast<int>(world.step);
        int number = 0;
        for (auto [id, rider] : world.riders) {
            if (step % WEAPON_STEPS == 0) {
                const auto weapon = static_cast<Weapon>(1 + (step / WEAPON_STEPS + static_cast<int>(id.index)) % (WEAPON_COUNT - 1));
                if (isCarried(weapon)) {
                    rider.machine.weapon_count[weapon] = 2;
                }
                rider.body.attack.selected = weapon;
                rider.machine.health = rider.machine.max_health;
                rider.body.health = rider.body.max_health;
            }
            if (rider.control != RiderControl::COMPUTER || number >= BESIDE) {
                continue;
            }
            const float ahead_of_me = number < 2 ? 0.0f : -4.0f, side = number % 2 == 0 ? APART : -APART;
            number++;
            if (!rider.body.on_bike || body.speed < 5) {
                continue;
            }
            const Vec3f way = RR_vec3Sub(body.pos, rider.machine.body.pos);
            const float ahead = std::clamp(RR_vec3Dot(way, body.axes.x) + ahead_of_me, -HARDEST, HARDEST);
            const float beside = std::clamp(RR_vec3Dot(way, body.axes.y) + side, -HARDEST, HARDEST);
            rider.machine.body.vel = RR_vec3Add(rider.machine.body.vel, RR_vec3Add(RR_vec3Scale(body.axes.x, ahead * PART), RR_vec3Scale(body.axes.y, beside * PART)));
        }
    };
    ride.race.hands = [&ride](const Rider& rider, std::size_t) {
        RiderInput input = roadInput(ride.world(), rider, std::sin(static_cast<float>(ride.world().step) * 0.01f) * 5);
        const std::uint32_t time = ride.world().step;
        constexpr RideButton BLOWS[] = {RideButton::PUNCH, RideButton::BACKHAND, RideButton::KICK};
        input.buttons.set(BLOWS[time / 25 % 3], time % 25 < 14);
        return input;
    };
}

RaceChoices chooseLively(const char* track) {
    RaceChoices choices = choose(track);
    choices.computer_riders.count = 10;
    choices.vehicles_per_km = 9;
    return choices;
}

// Which sounds a race asks for, and what stops them.
void testRaceSounds(Drawing& drawing, const std::string& folder, const std::string& rom_path) {
    GameSound& sound = silentSound();
    sound.load(rom_path);
    sound.waitUntilLoaded();
    const auto playing = [&] { return playingSounds(sound); };
    {
        SoundWatch watch(sound);
        Hands ride(drawing, chooseLively("base:track_milk_run"), folder);
        beLively(ride);
        ride.go(0.5);
        expect(watch.countOwn(SOUND_ENGINE_0_START) == 1 && playing() > 0, "on the grid the engine is started, once");
        ride.waitForStart();
        ride.go(60);
        const int engines = watch.count(SOUND_ENGINE_0_RUN), vehicles = watch.count(SOUND_CAR_ENGINE_1) + watch.count(SOUND_PICKUP_ENGINE) + watch.count(SOUND_TRUCK_ENGINE);
        const int blows = watch.count({SoundList::BLOW, SoundList::ZAP, SoundList::SPRAY}), swings = watch.count({SoundList::SWING}) + watch.count(SOUND_CHAIN_SWING) + watch.count(SOUND_SWING_HEAVY);
        const int crashes = watch.count({SoundList::CRASH}), landings = watch.count({SoundList::LAND});
        int cries = 0;
        for (const Voice voice : {Voice::SPORT_MALE, Voice::SPORT_FEMALE, Voice::CRUISER_MALE, Voice::CRUISER_FEMALE}) {
            cries += watch.count({cryList(voice, Cry::LIGHT), cryList(voice, Cry::HARD), cryList(voice, Cry::KO)});
        }
        const int placed = static_cast<int>(std::ranges::count_if(watch.played, [](const auto& one) { return one.options.place.has_value(); }));
        std::printf("      in a minute %zu sounds, %d different, %d with a place: engine %d, vehicles %d, swings %d, blows %d, cries %d, crashes %d, landings %d\n", watch.played.size(),
                    watch.different(), placed, engines, vehicles, swings, blows, cries, crashes, landings);
        expect(engines > 0 && vehicles > 0 && swings > 0 && blows > 0 && cries > 0 && crashes > 0 && landings > 0, "a race with everything in it asks for all kinds of sounds");
        expect(placed > 0 && placed < static_cast<int>(watch.played.size()), "some from a place, the player's own from the middle");

        ride.tap(SDL_SCANCODE_ESCAPE);
        ride.go(1);
        const std::size_t before = watch.played.size();
        ride.go(1);
        expect(ride.screen.menu() != nullptr && playing() == 0 && watch.played.size() == before, "in the pause menu nothing is heard, and nothing new begins");
        ride.tap(SDL_SCANCODE_ESCAPE);
        ride.go(0.5);
        expect(ride.screen.menu() == nullptr && playing() > 0 && watch.played.size() > before, "after it the engine is there again");
        watch.played.clear();
        ride.race.restart();
        ride.go(0.5);
        expect(ride.world().race.phase == RacePhase::COUNTDOWN && watch.countOwn(SOUND_ENGINE_0_START) == 1, "after a restart the engine is started again");
        ride.go(3);
        ride.race.stage = [](World& world) { world.race.phase = RacePhase::OVER; };
        ride.go(0.2);
        watch.played.clear();
        ride.go(3);
        expect(ride.screen.isRaceOver() && playing() > 0 && !watch.played.empty(), "with the results the race goes on behind them, and is heard");
    }
    sound.update(Hands::startSettings(), 0);
    expect(playing() == 0, "until the player leaves them");
    for (const RideEventKind kind : {RideEventKind::WRECKED, RideEventKind::BUSTED}) {
        SoundWatch watch(sound);
        Hands ride(drawing, chooseLively("base:track_milk_run"), folder);
        ride.waitForStart();
        ride.race.hit = {.kind = kind, .other = ride.race.ownRiders()[0]};
        ride.race.has_hits = true;
        ride.go(0.2);
        ride.race.has_hits = false;
        const bool is_busted = kind == RideEventKind::BUSTED;
        ride.race.stage = [&](World& world) {
            RacerInfo& info = world.riders.find(ride.race.ownRiders()[0])->info;
            (is_busted ? info.busted : info.wrecked) = true;
            world.race.phase = RacePhase::OVER;
        };
        ride.go(0.3);
        ride.go(5);
        expect(watch.count({is_busted ? SoundList::BUSTED : SoundList::WRECKED}) == 0 && playing() == 0, "nothing is heard behind the results of somebody who is out: his own page comes next");
    }
    {
        Hands ride(drawing, chooseLively("base:track_milk_run"), folder);
        ride.go(2);
        expect(playing() > 0, "a race is heard");
    }
    sound.update(Hands::startSettings(), 0);
    expect(playing() == 0, "and no more once it is left");
}

// All modes, one to four players, few and many riders, on tracks from all over the list.
void testSoundsEverywhere(Drawing& drawing, const std::string& folder) {
    GameSound& sound = silentSound();
    std::vector<TextId> tracks;
    for (const auto& entry : drawing.assets.tracks) {
        tracks.push_back(entry.id);
    }
    constexpr int RACES = 24;
    int wrong = 0;
    for (int number = 0; number < RACES; number++) {
        const auto mode = static_cast<GameMode>(number % GAME_MODE_COUNT);
        const int players = 1 + (number / GAME_MODE_COUNT + number) % MAX_SCREEN_PLAYERS;
        const TextId& track = tracks[static_cast<std::size_t>(number) * tracks.size() / RACES];
        RaceChoices choices = choose(track.text().c_str(), players, mode);
        choices.computer_riders.count = number % 6 == 5 ? MOST_COMPUTER_RIDERS : 3 + number;
        choices.vehicles_per_km = 9;
        SoundWatch watch(sound);
        std::vector<float> samples;
        int most = 0, starts = 0;
        {
            Hands ride(drawing, choices, folder, 30);
            ride.settings.music_volume_race = ride.settings.music_volume_menu = 0;
            beLively(ride);
            sound.recording = &samples;
            for (int second = 0; second < 15; second++) {
                ride.go(1);
                starts = second == 0 ? static_cast<int>(std::ranges::count_if(watch.played, [](const auto& one) { return !one.options.place; })) : starts;
                most = std::max(most, playingSounds(sound));
            }
            sound.recording = nullptr;
        }
        sound.update(Hands::startSettings(), 0);
        const auto broken = std::ranges::count_if(samples, [](float sample) { return !(std::abs(sample) <= 1); });
        const float loudest = std::ranges::max(samples, {}, [](float sample) { return std::abs(sample); });
        const int left = playingSounds(sound);
        const bool is_right = broken == 0 && std::abs(loudest) > 0.05f && starts >= players && left == 0;
        wrong += is_right ? 0 : 1;
        std::printf("      %s, mode %d, %d players, %d riders: %zu sounds, %d at once, %.2f loud%s\n", track.text().c_str(), static_cast<int>(mode), players, choices.computer_riders.count,
                    watch.played.size(), most, std::abs(loudest), is_right ? "" : std::format("  WRONG: {} broken, {} at the start, {} left", broken, starts, left).c_str());
    }
    expect(wrong == 0, "any track, mode, and number of players and riders can be heard, and ends in silence");
}

// Four at one PC, who end up on roads far from each other.
void testFreeRoam(Drawing& drawing, const std::string& folder) {
    RaceChoices choices = choose("base:track_bayside", 4, GameMode::FREE_ROAM);
    choices.vehicles_per_km = 5;
    choices.people_per_km = 2.5f;
    {
        const auto lengthsOf = [](const RaceChoices& of) { return std::pair(rulesOf(of).day_minutes, rulesOf(of).weather_minutes); };
        RaceChoices other = choices;
        expect(lengthsOf(other) == std::pair(10.0f, 5.0f), "a free roam has a day of 10 minutes and other weather every 5");
        other.mode = GameMode::THRASH;
        expect(lengthsOf(other) == std::pair(0.0f, 0.0f), "in any other race the sky stands still");
        other.day_minutes = 3;
        other.weather_minutes = 2;
        expect(lengthsOf(other) == std::pair(3.0f, 2.0f), "unless the player wants it otherwise");
        other = choices;
        other.player_count = 1;
        other.weather_minutes = 0.05f;
        std::vector<Weather> seen[2];
        for (std::vector<Weather>& weathers : seen) {
            Hands changing(drawing, other, folder, 30);
            for (int i = 0; i < 40; i++) {
                changing.go(1);
                if (const Weather& now = changing.world().sky.weather; weathers.empty() || weathers.back() != now) {
                    weathers.push_back(now);
                }
            }
            expect(changing.world().sky.sun_height < 42, "the sun goes down meanwhile");
        }
        std::set<std::size_t> kinds;
        for (const Weather& weather : seen[0]) {
            kinds.insert(static_cast<std::size_t>(std::ranges::find(weatherKinds(), weather, &WeatherKind::weather) - weatherKinds().begin()));
        }
        expect(seen[0].size() >= 12 && kinds.size() >= 5 && !kinds.contains(weatherKinds().size()), std::format("the weather changed {} times, {} kinds", seen[0].size() - 1, kinds.size()).c_str());
        expect(seen[0] == seen[1], "the same race has the same weather");
    }
    Hands ride(drawing, choices, folder, 30);
    ride.go(1);
    ride.picture("roam_countdown");
    ride.race.hands = [&](const Rider& rider, std::size_t) { return roamInput(ride.world(), rider); };
    ride.waitForStart();
    ride.go(4);
    ride.picture("roam_start");
    const RoadMap& roads = *ride.world().content.road_map;
    ride.race.stage = [&](World& world) {
        for (std::size_t i = 1; i < ride.race.ownRiders().size(); i++) {
            Rider& rider = *world.riders.find(ride.race.ownRiders()[i]);
            const Vec2f place = roads.middleAt({roads.curveCount() * static_cast<int>(i) / 4, 0.5f});
            rider.machine.body.pos = {place.x, place.y, rider.machine.body.pos.z};
            rider.wish = StateOrder::PUT_BACK;
        }
    };
    ride.go(0.3);
    ride.race.stage = {};
    for (const int seconds : {15, 45, 90}) {
        ride.go(seconds == 15 ? 15 : seconds == 45 ? 30 : 45);
        ride.picture(std::format("roam_{}", seconds));
        for (std::size_t i = 0; i < 4; i++) {
            int cars = 0, people = 0;
            const auto is_near = [&](const auto& thing) { return RR_vec3Distance(thing.body.pos, ride.rider(i).machine.body.pos) < 600; };
            for (const auto [id, car] : ride.world().vehicles) {
                cars += is_near(car) ? 1 : 0;
            }
            for (const auto [id, person] : ride.world().people) {
                people += is_near(person) ? 1 : 0;
            }
            expect(cars > 0 && people + cars > 2, std::format("player {} has {} cars and {} people around after {} s", i + 1, cars, people, seconds).c_str());
        }
    }
    expect(ride.world().race.phase == RacePhase::RACING, "it goes on");
    ride.tap(SDL_SCANCODE_ESCAPE);
    ride.go(0.5);
    ride.picture("roam_pause");
}

// The same hands for a race whose steps are done again, and for one whose steps are done once: each sound is heard once.
void testSoundsOnce(Drawing& drawing, const std::string& folder) {
    GameSound& sound = silentSound();
    for (const double rate : {60.0, 144.0, 20.0}) {
        RaceChoices choices = chooseLively("base:track_bayside");
        Settings settings = Hands::startSettings();
        settings.vary_sounds = false;
        RecordedRace<LocalRace> redone(drawing.assets, choices, settings.bugs, 1);
        RecordedRace<OnceRace> once(drawing.assets, choices, settings.bugs, 1);
        redone.is_fight = once.is_fight = true;
        GameUi redone_ui(settings), once_ui(settings);
        RaceScreen redone_screen(drawing, redone, redone_ui, settings, folder + "/settings.txt", choices, nullptr, sound);
        RaceScreen once_screen(drawing, once, once_ui, settings, folder + "/settings.txt", choices, nullptr, sound);
        // By step: how loud each sound that begins there is, as which one of several is up to chance.
        using Volumes = std::map<std::uint32_t, std::vector<float>>;
        Volumes redone_volumes, once_volumes;
        const auto moveOn = [&](RaceScreen& screen, const LocalRace& race, bool is_redone, Volumes& volumes, Uint64 now) {
            const std::uint32_t told = race.world().step + (is_redone ? 0 : 1);
            sound.on_play = [&, told](SoundNumber, const PlayOptions& options) { volumes[told].push_back(options.volume); };
            screen.moveOn(now);
            sound.on_play = nullptr;
        };
        constexpr SDL_Scancode KEYS[] = {SDL_SCANCODE_A, SDL_SCANCODE_D, SDL_SCANCODE_SPACE, SDL_SCANCODE_V, SDL_SCANCODE_C, SDL_SCANCODE_X};
        std::array<bool, std::size(KEYS)> is_down = {};
        Random random;
        random.seed = 11;
        constexpr Uint64 START = SDL_NS_PER_SECOND;
        Uint64 next_event = START;
        for (RaceScreen* const screen : {&redone_screen, &once_screen}) {
            screen->handleEvent(keyEvent(SDL_SCANCODE_W, true, START));
        }
        for (int picture = 0; picture < 40 * rate; picture++) {
            const Uint64 now = START + static_cast<Uint64>(picture * 1e9 / rate);
            for (; next_event <= now; next_event += 1'000'000 + static_cast<Uint64>(RR_rand01(random) * 120e6f)) {
                const auto key = static_cast<std::size_t>(RR_rand01(random) * (static_cast<float>(std::size(KEYS)) - 0.01f));
                is_down[key] = !is_down[key];
                redone_screen.handleEvent(keyEvent(KEYS[key], is_down[key], next_event));
                once_screen.handleEvent(keyEvent(KEYS[key], is_down[key], next_event));
            }
            reportAlive();
            moveOn(redone_screen, redone, true, redone_volumes, now);
            moveOn(once_screen, once, false, once_volumes, now);
        }
        const std::uint32_t last = redone.world().step - 1;  // the one after it isn't over yet
        std::size_t sounds = 0;
        std::uint32_t first_wrong = 0;
        for (std::uint32_t step = 1; step <= last && first_wrong == 0; step++) {
            sounds += once_volumes[step].size();
            first_wrong = redone_volumes[step] == once_volumes[step] ? 0 : step;
        }
        std::printf("      %.0f pictures: %u steps, %d done again, %zu sounds, first different step %u\n", rate, last, redone.redone, sounds, first_wrong);
        expect(redone.redone > 100 && sounds > 100 && first_wrong == 0, "steps that are done again are heard once, as they were in the end");
    }
}

// For listening: a minute of a race, and each kind of sound as the race would ask for it. With the ROM's sounds, so never into git.
void writeRaceSounds(Drawing& drawing, const std::string& folder, const std::string& rom_path) {
    GameSound& sound = silentSound();
    sound.load(rom_path);
    sound.waitUntilLoaded();
    std::vector<float> samples;
    const auto save = [&](const std::string& name) {
        writeWav(fs::path(folder) / (name + ".wav"), samples, sound.mixer().channels());
        samples.clear();
    };
    Settings quiet = Hands::startSettings();
    quiet.music_volume_race = quiet.music_volume_menu = 0;
    for (const auto& [name, has_music, has_others] : {std::tuple("race_60_seconds", true, true), std::tuple("race_60_seconds_without_music", false, true), std::tuple("race_60_seconds_only_own_engine", false, false)}) {
        Hands ride(drawing, chooseLively("base:track_milk_run"), folder);
        if (!has_music) {
            ride.settings.music_volume_race = 0;
        }
        ride.settings.other_engines = has_others;
        beLively(ride);
        sound.recording = &samples;
        ride.go(60);
        sound.recording = nullptr;
        save(name);
    }

    RaceChoices choices = chooseLively("base:track_milk_run");
    Hands ride(drawing, choices, folder);
    ride.waitForStart();
    ride.go(4);
    World world = ride.world();
    const RiderId own_id = ride.race.ownRiders()[0];
    Rider& own = *world.riders.find(own_id);
    Rider* other = nullptr;
    for (auto [id, rider] : world.riders) {
        if (rider.control == RiderControl::COMPUTER && other == nullptr) {
            other = &rider;
        }
    }
    other->machine.body.pos = other->body.body.pos = RR_vec3Add(own.machine.body.pos, {6, 0, 0});
    sound.stopEffects();
    RaceSfx sfx(sound, 9);
    sfx.world = &world;
    sfx.listeners = {own_id};
    sfx.varies = true;
    sfx.phase_seconds = 20;
    Uint64 now = 0;
    sound.update(quiet, now += SDL_NS_PER_SECOND);
    const auto listen = [&](double seconds, const std::function<void(double)>& each = nullptr) {
        const float step = world.rules.stepSeconds();
        for (double time = 0; time < seconds; time += step) {
            if (each) {
                each(time / seconds);
            }
            stopUnwanted(sfx, sfx.slotsOf(own_id));
            stopUnwantedSiren(sfx);
            sound.update(quiet, now += static_cast<Uint64>(step * 1e9f));
            sfx.frame++;
            sfx.clock += step;
        }
    };
    const auto record = [&](const std::string& name, const std::function<void()>& what, int times = 1, double seconds = 1.2) {
        SoundWatch watch(sound);
        sound.recording = &samples;
        for (int i = 0; i < times; i++) {
            what();
            listen(seconds);
        }
        sound.recording = nullptr;
        const float loudest = samples.empty() ? 0 : std::abs(std::ranges::max(samples, {}, [](float sample) { return std::abs(sample); }));
        std::printf("      %-26s %2zu sounds, %.2f loud\n", name.c_str(), watch.played.size(), loudest);
        expect(!watch.played.empty() && loudest > 0.005f, (name + " can be heard").c_str());
        sound.stopEffects();
        listen(0.3);
        save(name);
    };
    const auto recordLasting = [&](const std::string& name, double seconds, const std::function<void(double)>& each) { record(name, [&] { listen(seconds, each); }, 1, 0.4); };

    // How far it is, from 0 to 1: up through the gears, then the throttle is let go.
    for (const int number : {0, 1, 12, 13, 23, 25}) {
        own.bike = bikeId(number);
        const float most = own.machine.params.max_rpm;
        recordLasting("engine_" + own.bike.text().substr(5), 8, [&](double part) {
            const bool pulls = part < 0.8;
            own.machine.avg_rpm = own.machine.rpm = most * static_cast<float>(pulls ? 0.3 + 0.65 * std::fmod(part * 5, 1.0) : 0.95 - (part - 0.8) * 4);
            own.machine.desired_rpm = pulls ? most : 0;
            RR_sfxEngine(sfx, own);
        });
    }
    own.bike = choices.players[0].bike;

    // The engine of somebody else: beside one's own, then coming past from behind and ahead of one, 20 metres a second faster.
    Body& others = other->machine.body;
    const Vec3f stays = others.pos;
    own.machine.avg_rpm = own.machine.rpm = other->machine.avg_rpm = other->machine.rpm = 7000;
    own.machine.desired_rpm = other->machine.desired_rpm = 10000;
    other->machine.rider_on = true;
    other->machine.tumbling = own.machine.tumbling = false;
    recordLasting("engine_own_alone", 3, [&](double) { RR_sfxEngine(sfx, own); });
    for (const bool passes : {false, true}) {
        for (const bool with_own : {false, true}) {
            const Vec3f ahead = own.machine.body.axes.x;
            others.vel = RR_vec3Add(own.machine.body.vel, RR_vec3Scale(ahead, passes ? 20.0f : 0));
            recordLasting(std::string(passes ? "engine_comes_past" : "engine_beside") + (with_own ? "_with_own" : ""), passes ? 6 : 3, [&](double part) {
                const Vec3f to_side = RR_vec3Scale(own.machine.body.axes.y, 2.5f);
                others.pos = RR_vec3Add(RR_vec3Add(own.machine.body.pos, to_side), RR_vec3Scale(ahead, passes ? static_cast<float>(part * 120 - 60) : 0));
                if (with_own) {
                    RR_sfxEngine(sfx, own);
                }
                sfxOtherEngines(sfx);
            });
            sfx.other_engines.clear();
        }
    }
    others.pos = stays;
    recordLasting("skid", 2, [&](double part) {
        own.machine.wheel[WheelPlace::REAR].sliding_fract = static_cast<float>(1 - part * 0.6);
        RR_sfxSkid(sfx, own);
    });
    own.machine.wheel[WheelPlace::REAR].sliding_fract = 0;
    recordLasting("scrape", 1.5, [&](double) { RR_sfxScrape(sfx, own); });
    own.machine.state = BikeState::RIDING;
    own.machine.body.speed = 30;
    own.machine.obj[BikePoint::BODY].now.surface = Surface::GRASS;
    recordLasting("roll_on_grass", 2, [&](double) { RR_sfxRoll(sfx, own); });
    own.machine.obj[BikePoint::BODY].now.surface = Surface::DIRT_ROAD;
    recordLasting("roll_on_dirt", 2, [&](double) { RR_sfxRoll(sfx, own); });
    own.machine.tumbling = true;
    own.machine.airborne_timer = 0;
    recordLasting("slide_off_the_road", 2, [&](double) { RR_sfxRoll(sfx, own); });
    own.machine.obj[BikePoint::BODY].now.surface = Surface::ROAD;
    recordLasting("slide_on_the_road", 2, [&](double) { RR_sfxRoll(sfx, own); });
    own.machine.tumbling = false;

    record("wheels_landing", [&] { RR_sfxWheelsLand(sfx, own, 2000, Surface::ROAD); }, 4);
    record("bike_hits_ground", [&] { RR_sfxBikeHitGround(sfx, own, 3000, Surface::ROAD); }, 3);
    record("bike_hits_water", [&] { RR_sfxBikeHitGround(sfx, own, 3000, Surface::WATER); }, 2, 2);
    for (const float hit : {800.0f, 3000.0f, 10000.0f, 20000.0f}) {
        record(std::format("crash_{}", static_cast<int>(hit)), [&] { RR_sfxCrash(sfx, own, hit); }, 3);
    }
    record("bikes_bump", [&] { RR_sfxBikesBump(sfx, own, *other, 1000); }, 3);
    record("wheel_jam", [&] { RR_sfxWheelJam(sfx, own, *other); }, 2);
    record("body_hits_light", [&] { RR_sfxRiderImpact(sfx, own, 150); }, 3);
    record("body_hits_medium", [&] { RR_sfxRiderImpact(sfx, own, 400); }, 3);
    record("body_hits_hard", [&] { RR_sfxRiderImpact(sfx, own, 1000); }, 3);
    record("person_hit_by_bike", [&] { RR_sfxBikeHitProp(sfx, own, 1000); }, 3, 1.5);
    record("person_struck", [&] { RR_sfxPropStruck(sfx, own); }, 3, 1.5);
    record("cow_hit", [&] { RR_sfxCowHit(sfx, own, 3000); }, 2, 2);
    record("horse_hit", [&] { RR_sfxHorseHit(sfx, own, 3000); }, 2, 2);

    // Fists and feet are silent, as in the original.
    constexpr std::pair<const char*, std::pair<AttackMove, Weapon>> SWINGS[] = {
        {"bat", {AttackMove::WEAPON, Weapon::BASEBALL_BAT}}, {"hammer", {AttackMove::WEAPON, Weapon::HAMMER}},
        {"spiked_club", {AttackMove::WEAPON, Weapon::SPIKED_CLUB}}, {"chain", {AttackMove::CHAIN, Weapon::CHAIN}}, {"cattle_prod", {AttackMove::CATTLE_PROD, Weapon::CATTLE_PROD}},
        {"mace_spray", {AttackMove::MACE_SPRAY, Weapon::MACE_SPRAY}}};
    for (const auto& [name, swing] : SWINGS) {
        record(std::string("swing_") + name, [&] { RR_sfxAttackSwing(sfx, own, swing.first, swing.second); }, 3);
    }
    record("weapon_select", [&] {
        for (const Weapon weapon : {Weapon::HANDS, Weapon::BATON, Weapon::HAMMER, Weapon::TAZER, Weapon::CHAIN}) {
            RR_sfxWeaponSelect(sfx, weapon);
            listen(0.5);
        }
    });
    record("weapon_found", [&] { RR_sfxWeaponGet(sfx, WeaponGet::FOUND, own); }, 2);
    record("weapon_stolen", [&] { RR_sfxWeaponGet(sfx, WeaponGet::STOLEN, own); }, 2);
    constexpr std::pair<const char*, int> VOICES[] = {{"sport_man", 0}, {"sport_woman", 10}, {"cruiser_man", 20}, {"cruiser_woman", 30}};
    for (const auto& [name, skin] : VOICES) {
        other->figure = originalFigure(skin);
        record(std::string("struck_") + name, [&] {
            RR_sfxRiderStruck(sfx, own, *other, AttackMove::PUNCH_TAP, false);
            listen(1.2);
            RR_sfxRiderStruck(sfx, own, *other, AttackMove::PUNCH, false);
            listen(1.2);
            RR_sfxRiderStruck(sfx, own, *other, AttackMove::KICK, true);
        }, 2, 2);
    }
    record("bike_struck", [&] { RR_sfxBikeStruck(sfx, own, *other); }, 2);

    const Vec3f here = own.body.body.pos;
    for (const VehicleKind kind : {VehicleKind::CAR, VehicleKind::PICKUP_TRUCK, VehicleKind::TRUCK, VehicleKind::POLICE_CAR, VehicleKind::AMBULANCE}) {
        constexpr const char* NAMES[] = {"car", "pickup_truck", "truck", "police_car", "ambulance"};
        const VehicleId id = world.vehicles.add({});
        Vehicle& vehicle = *world.vehicles.find(id);
        vehicle.kind = kind;
        vehicle.mode = kind == VehicleKind::POLICE_CAR ? DriveMode::OVERTAKE : DriveMode::LANE;
        vehicle.body.speed = 30;
        vehicle.body.vel = {0, 30, 0};
        vehicle.pass_dist_sq = 400;
        recordLasting(std::string("passed_by_") + NAMES[static_cast<int>(kind) - 1], 6, [&](double part) {
            const float ahead = static_cast<float>(part - 0.5) * 180;
            vehicle.body.pos = RR_vec3Add(here, {5, ahead, 0});
            RR_sfxTraffic(sfx, id, vehicle);
        });
        world.vehicles.remove(id);
    }

    other->bike = bikeId(27);
    other->cpu.near_target = own_id;
    for (const bool is_woman : {false, true}) {
        other->figure = originalFigure(is_woman ? 42 : FIRST_POLICE_SKIN);
        other->machine.body.pos = other->body.body.pos = RR_vec3Add(own.machine.body.pos, {2, 0, 0});
        record(is_woman ? "policewoman_shouts" : "policeman_shouts", [&] {
            sfx.clock += 30;
            RR_sfxCopShout(sfx, *other);
        }, 3, 2);
    }
    recordLasting("police_bike_siren", 4, [&](double part) {
        other->machine.body.pos = RR_vec3Add(own.machine.body.pos, {static_cast<float>(1 - part) * 60, 3, 0});
        RR_sfxSiren(sfx, *other);
    });

    const std::pair<const char*, void (*)(RaceSfx&)> CARDS[] = {
        {"notice", RR_sfxNotice}, {"race_won", RR_sfxRaceWon}, {"race_qualified", RR_sfxRaceQualified}, {"race_lost", RR_sfxRaceLost}, {"wrecked", RR_sfxWrecked}, {"game_over", RR_sfxGameOver},
        {"busted_by_a_man", [](RaceSfx& all) { RR_sfxBusted(all, CopPicture::MALE); }}, {"busted_by_a_woman", [](RaceSfx& all) { RR_sfxBusted(all, CopPicture::FEMALE); }},
        {"statistics_batteries", RR_sfxStatBatteries}, {"statistics_accidents", RR_sfxStatAccidents}, {"statistics_hit_and_runs", RR_sfxStatHitAndRuns}, {"statistics_resisted", RR_sfxStatResisted},
        {"statistics_assaulted", RR_sfxStatAssaulted}, {"statistics_most_wanted", RR_sfxStatMostWanted}, {"statistics_punching_bag", RR_sfxStatPunchingBag}, {"statistics_weapons", RR_sfxStatWeapons},
        {"statistics_cage_rattler", RR_sfxStatCageRattler}, {"statistics_lightning_rod", RR_sfxStatLightningRod}};
    for (const auto& [name, play] : CARDS) {
        record(name, [&] { play(sfx); }, 2, 3.5);
    }
}

std::size_t programMemory() {
    PROCESS_MEMORY_COUNTERS_EX counters = {};
    counters.cb = sizeof(counters);
    GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters), sizeof(counters));
    return counters.PrivateUsage;
}

void testMemory(Drawing& drawing, const std::string& folder, int races) {
    constexpr double MB = 1024 * 1024;
    // The driver takes and gives back some 40 MB as it likes, so one look says little: what matters is that the
    // second half of the races gets as low as the first half was.
    double first_most = 0;
    double second_least = 1e9;
    double first_card = 0;
    double second_card = 1e9;
    for (int i = 0; i < races; i++) {
        Hands ride(drawing, choose(i % 2 == 0 ? "base:track_milk_run" : "base:track_sewers", i % 4 + 1, i % 2 == 0 ? GameMode::THRASH : GameMode::ONE_LAP, i % 3 == 0), folder, 30);
        ride.key(SDL_SCANCODE_W, true);
        ride.go(6);
        const double memory = programMemory() / MB;
        const double card = drawing.renderer->stats().memory_used / MB;
        if (i < races / 2) {
            first_most = std::max(first_most, memory);
            first_card = std::max(first_card, card);
        } else {
            second_least = std::min(second_least, memory);
            second_card = std::min(second_card, card);
        }
        if (i % 8 == 7 || i == races - 1) {
            std::printf("      after %d races: %.1f MB, card %.1f MB\n", i + 1, memory, card);
        }
    }
    expect(second_least < first_most + 4 && second_card < first_card + 4, "the memory doesn't grow from race to race");
}

}  // namespace

// The race behind the title, which nobody rides.
void testDemo(Drawing& drawing, const std::string& folder) {
    RaceChoices demo = choose("base:track_milk_run");
    demo.demo = 0;
    demo.computer_riders.count = 11;
    {
        LocalRace race(drawing.assets, demo, {}, 1);
        std::vector<RideEvent> events;
        const int most = 500 * race.world().rules.steps_per_second;
        while (race.world().race.phase != RacePhase::OVER && static_cast<int>(race.world().step) < most) {
            events.clear();
            race.step({}, events);
        }
        int finished = 0;
        for (const auto [id, rider] : race.world().riders) {
            finished += rider.info.finished ? 1 : 0;
            expect(rider.control == RiderControl::COMPUTER, "only the computer rides in a demo");
        }
        std::printf("      a demo is over after %.0f s, %d of %zu in the finish\n", static_cast<double>(race.world().race.clock), finished, race.world().riders.size());
        expect(race.world().race.phase == RacePhase::OVER && finished > 0 && !race.canStop() && !race.canRestart(), "it gets to its end by itself");
    }
    {
        Hands ride(drawing, demo, folder);
        ride.go(9);
        savePicture(ride.look(1280, 720), folder + "/demo.ppm");
        expect(ride.screen.menu() == nullptr, "no menu is open over it");
        ride.tap(SDL_SCANCODE_X);
        ride.go(1);
        savePicture(ride.look(1280, 720), folder + "/demo_other_camera.ppm");
        expect(!ride.screen.isDone(), "any key only takes the other camera");
        ride.race.stage = [](World& world) { world.race.phase = RacePhase::OVER; world.phase_seconds = 0; };
        ride.go(1);
        ride.race.stage = {};
        expect(!ride.screen.isDone(), "its finish is shown for a while");
        ride.go(5);
        expect(ride.screen.isDone() && ride.screen.hasEnded(), "then it ends by itself");
    }
    {
        Hands ride(drawing, demo, folder);
        ride.go(1);
        ride.key(SDL_SCANCODE_RETURN, true);
        expect(ride.screen.isDone() && !ride.screen.hasEnded(), "Enter leaves it");
    }
    for (const bool is_big_game : {true, false}) {
        RaceChoices choices = choose("base:track_milk_run");
        if (is_big_game) {
            choices.big_game.emplace();
        }
        Hands ride(drawing, choices, folder);
        ride.go(1);
        ride.race.stage = [&](World& world) {
            world.riders.find(ride.race.ownRiders()[0])->info.wrecked = true;
            world.race.phase = RacePhase::OVER;
        };
        ride.go(1);
        expect(ride.screen.hasEnded() && ride.screen.isDone() == is_big_game && (ride.screen.menu() == nullptr) == is_big_game,
               is_big_game ? "who is wrecked in the Big Game leaves the race at once" : "in other races the end screen comes first");
    }
}

// A race on the map of a mod, and then one on the original's as if nothing had been. `mods`: a folder with the mod.
void testModMap(Drawing& drawing, const std::string& folder, const fs::path& mods_folder) {
    std::vector<std::string> problems;
    const std::vector<Mod> mods = readMods(mods_folder, problems);
    const std::vector<ModMap> maps = mapsOf(mods);
    expect(problems.empty() && maps.size() == 1, "the mod has a map");
    if (maps.empty()) {
        return;
    }
    const std::uint32_t before = checksumOf(raceContent(drawing.assets));
    const Uint64 start = SDL_GetTicks();
    expect(useWorlds(drawing, {}, &maps.front()), "it is loaded");
    std::printf("      in %llu ms\n", SDL_GetTicks() - start);
    RaceChoices choices = choose(mapTrackId(maps.front().id, 0).text().c_str());
    choices.mode = GameMode::THREE_LAPS;
    choices.computer_riders.count = 9;
    {
        LocalRace race(drawing.assets, choices, {}, 1, mods);
        expect(!race.ownRiders().empty(), "a race begins there");
        std::vector<Vec3f> places;  // of all who are there at the start: they stay in the same order, and police may join behind them
        std::vector<float> ridden(race.world().riders.size());
        for (const auto [id, rider] : race.world().riders) {
            places.push_back(rider.machine.body.pos);
        }
        std::vector<RideEvent> events;
        float lowest = 1e9f;
        for (int i = 0; i < 60 * race.world().rules.steps_per_second; i++) {
            events.clear();
            race.step({}, events);
            std::size_t number = 0;
            for (const auto [id, rider] : race.world().riders) {
                if (number == places.size()) {
                    break;
                }
                const Vec3f& now = rider.machine.body.pos;
                lowest = std::min(lowest, now.z);
                ridden[number] += RR_vec3Distance(now, places[number]);
                places[number++] = now;
            }
        }
        int moving = 0, others = 0;
        std::size_t number = 0;
        for (const auto [id, rider] : race.world().riders) {
            if (number == places.size()) {
                break;
            }
            if (rider.control == RiderControl::COMPUTER) {
                others++;
                const float from_middle = std::hypot(places[number].x, places[number].y);
                moving += ridden[number] > 800 && from_middle > 350 && from_middle < 760 ? 1 : 0;  // where the ring is
                std::printf("      %.0f m in a minute, now %.0f m from the middle\n", static_cast<double>(ridden[number]), static_cast<double>(from_middle));
            }
            number++;
        }
        expect(others == 9 && moving >= 8, "the computer's riders find their way round");
        expect(lowest > -60, "nobody falls out of the world");
    }
    std::shared_ptr<const Replay> replay;
    Vec3f end;
    {
        Hands ride(drawing, choices, folder, 60, {}, {}, nullptr, mods);
        ride.go(2);
        savePicture(ride.look(1280, 720), folder + "/map_start.ppm");
        ride.go(10);
        savePicture(ride.look(1280, 720), folder + "/map_later.ppm");
        ride.key(SDL_SCANCODE_UP, true);
        ride.go(8);
        ride.key(SDL_SCANCODE_UP, false);
        end = ride.world().riders.find(ride.race.ownRiders()[0])->machine.body.pos;
        if (const std::optional<Replay> taken = ride.race.takeReplay()) {
            if (std::optional<Replay> read = unpackReplay(packReplay(*taken))) {
                replay = std::make_shared<const Replay>(std::move(*read));
            }
        }
    }
    useWorlds(drawing, {});
    expect(replay != nullptr, "the race is kept, also as a file");
    if (replay) {
        const std::vector<ModMap> kept = mapsWith(replay->mods, replay->track);
        expect(useWorlds(drawing, worldsOf(replay->mods), mapOfTrack(kept, replay->track)) && drawing.original, "its map is in the replay");
        std::string problem;
        const std::unique_ptr<ReplayRace> race = ReplayRace::open(drawing.assets, replay, ReplayPart::WHOLE_RACE, {}, problem);
        expect(race != nullptr, ("it can be watched " + problem).c_str());
        if (race) {
            Hands watcher(drawing, choices, folder, 60, {}, {}, race.get());
            watcher.go(19);
            const Vec3f place = race->world().riders.find(replay->own_riders[0])->machine.body.pos;
            std::printf("      after %.1f s of %.1f he is %.1f m from where the race was left\n", static_cast<double>(race->seconds()), static_cast<double>(replay->steps.size()) / replay->steps_per_second,
                        static_cast<double>(RR_vec3Distance(place, end)));
            expect(RR_vec3Distance(place, end) < 60, "and goes the same way");
            savePicture(watcher.look(1280, 720), folder + "/map_replay.ppm");
        }
        useWorlds(drawing, {});
    }
    expect(!drawing.original && checksumOf(raceContent(drawing.assets)) == before, "afterwards the original's world is what it was");
    Hands ride(drawing, choose("base:track_milk_run"), folder);
    ride.go(2);
    savePicture(ride.look(1280, 720), folder + "/map_original_again.ppm");
}

// One rider with a model of his own: he looks different, on both kinds of bikes, and nobody else does.
void testRiderModels(Drawing& drawing, const std::string& folder) {
    std::vector<TestNode> boxes;
    for (const std::string_view name : RIDER_BONE_NAMES) {
        boxes.push_back({std::string(name), boxes.empty() ? -1 : 0, {}, 0.3f});
    }
    const auto modWith = [&](const std::string& in_race) {
        Mod mod;
        mod.info = {.id = "test_mod"};
        mod.files = {{"models/model_box.glb", movingGlb(boxes, "", "red")},
                     {"main.lua", "content.addRiderModel('test_mod:box', { sport = 'test_mod:model_box' })\n"
                                  "events.onRaceStart(function()\n  local first, second = race.riders()[1], race.riders()[2]\n" + in_race + "end)"}};
        return std::vector<Mod>{mod};
    };
    for (const char* const bike : {"base:bike_dumoto_500", "base:bike_razorback_1600"}) {
        const auto ride = [&](const std::string& in_race, const char* name) {
            const std::vector<Mod> mods = modWith(in_race);
            RaceChoices choices = choose("base:track_milk_run");
            choices.players[0].bike = *TextId::parse(bike);
            choices.computer_riders.count = 1;
            Hands hands(drawing, choices, folder, 60, {}, {}, nullptr, mods);
            hands.go(0.5);
            std::array<Picture, 2> pictures;
            std::size_t number = 0;
            for (const auto [id, rider] : hands.world().riders) {
                const Vec3f at = rider.machine.body.pos;
                pictures[number] = lookFrom(drawing, hands, {at.x + 1.5f, at.y + 1.8f, at.z + 1.2f}, {at.x, at.y, at.z + 0.6f});
                savePicture(pictures[number], std::format("{}/rider_model_{}_{}_{}.ppm", folder, bike + 5, name, number));
                number++;
            }
            expect(hands.race.problem().empty(), hands.race.problem().empty() ? name : hands.race.problem().c_str());
            return pictures;
        };
        const auto usual = ride("", "usual"), one = ride("  first.setModel('test_mod:box')\n", "one");
        const auto back = ride("  first.setModel('test_mod:box') first.setModel(nil)\n", "back");
        expect(usual[0].pixels != one[0].pixels, "he looks different");
        expect(usual[0].pixels == back[0].pixels && usual[1].pixels == back[1].pixels, "and as before without it");
    }
    expect(drawing.renderer->stats().validation_messages == 0, "Vulkan has nothing to say");
}

// What a mod lets the riders say in a race with everything in it: how often each line comes, and how many talk at once.
// `track`: one of the game's, where the mod then has to do it too. Empty: a mod's.
void listenToRiders(Drawing& drawing, const fs::path& mods_folder, const std::string& track) {
    std::vector<std::string> problems;
    std::vector<Mod> mods = readMods(mods_folder, problems);
    if (!track.empty()) {
        for (Mod& mod : mods) {
            std::string& script = mod.files["main.lua"];
            if (const std::size_t at = script.find("options.everywhere"); at != std::string::npos) {
                script.replace(at, std::string("options.everywhere").size(), "true");
                // Now and then one of them flies, and another has people in the way.
                script += "\nevents.onStep(function()\n"
                          "  local second = race.step() / race.stepsPerSecond()\n"
                          "  if second < 10 or second % 10 ~= 0 then return end\n"
                          "  local riders = race.riders()\n"
                          "  local jumper, other = riders[2 + second / 10 % 5], riders[7 + second / 10 % 5]\n"
                          "  local x, y = jumper.velocity()\n"
                          "  jumper.setVelocity(x, y, 9)\n"
                          "  local from_x, from_y, z = other.position()\n"
                          "  x, y = other.velocity()\n"
                          "  for i = 1, 4 do race.addPerson({ x = from_x + x * i / 4, y = from_y + y * i / 4, z = z, stays = true }) end\n"
                          "end)\n";
            }
        }
    }
    const std::vector<ModMap> maps = mapsOf(mods);
    if (!problems.empty() || maps.empty()) {
        expect(false, problems.empty() ? "there is no map" : problems.front().c_str());
        return;
    }
    expect(!track.empty() || useWorlds(drawing, {}, &maps.front()), "a map");
    RaceChoices choices = choose(track.empty() ? mapTrackId(maps.front().id, 2).text().c_str() : track.c_str());
    choices.computer_riders.count = 11;
    choices.people_per_km = 30;
    choices.police = PoliceChoice{.most_riders = 3, .per_km = 2};
    LocalRace race(drawing.assets, choices, {}, 1, mods);
    expect(race.problem().empty(), race.problem().empty() ? "the mods load" : race.problem().c_str());
    std::map<std::string, int> said, voices;
    std::set<std::uint32_t> known;
    std::vector<RideEvent> events;
    int blows = 0, people = 0;
    float longest_jump = 0;
    constexpr int SECONDS = 240;
    const int steps = race.world().rules.steps_per_second;
    for (int i = 0; i < SECONDS * steps; i++) {
        events.clear();
        race.step({}, events);
        blows += static_cast<int>(std::ranges::count(events, RideEventKind::BLOW, &RideEvent::kind));
        people += static_cast<int>(std::ranges::count(events, RideEventKind::HIT_PERSON, &RideEvent::kind));
        for (const auto [id, rider] : race.world().riders) {
            longest_jump = std::max(longest_jump, rider.machine.tumbling ? 0 : rider.machine.airborne_timer);
        }
        for (const Cue& cue : race.world().cues.all) {
            if (cue.kind == CueKind::SOUND && known.insert(cue.number).second) {
                said[cue.what.text()]++;
            }
        }
    }
    for (const auto [id, rider] : race.world().riders) {
        std::printf("      %s%s: %s, %s\n", rider.name.c_str(), rider.info.is_cop ? " (police)" : "", rider.model.text().c_str(), rider.voice.text().c_str());
    }
    for (const auto& [line, times] : said) {
        std::printf("      %3d %s\n", times, line.c_str());
    }
    std::printf("      %zu lines, %zu different, and %d blows with a cry in %d s; the song: %s\n", known.size(), said.size(), blows, SECONDS, race.world().cues.song.text().c_str());
    std::printf("      %d times a bike ran into somebody; the longest jump: %.2f s\n", people, longest_jump);
    expect(race.problem().empty() && !said.empty(), "they talk");
    useWorlds(drawing, {});
}

// Everybody in a race on a mod's map from near by, on the grid and on the way.
void lookAtRiders(Drawing& drawing, const std::string& folder, const fs::path& mods_folder) {
    std::vector<std::string> problems;
    const std::vector<Mod> mods = readMods(mods_folder, problems);
    const std::vector<ModMap> maps = mapsOf(mods);
    if (!problems.empty() || maps.empty()) {
        expect(false, problems.empty() ? "there is no map" : problems.front().c_str());
        return;
    }
    expect(useWorlds(drawing, {}, &maps.front()), "a map");
    RaceChoices choices = choose(mapTrackId(maps.front().id, 0).text().c_str());
    choices.computer_riders.count = 15;
    const Uint64 start = SDL_GetTicks();
    Hands ride(drawing, choices, folder, 60, {}, {}, nullptr, mods);
    std::printf("      starts in %llu ms\n", SDL_GetTicks() - start);
    expect(ride.race.problem().empty(), ride.race.problem().empty() ? "the mods load" : ride.race.problem().c_str());
    ride.race.hands = [&](const Rider& rider, std::size_t) { return roadInput(ride.world(), rider, 0); };
    for (const char* const when : {"grid", "way"}) {
        for (const auto [id, rider] : ride.world().riders) {
            const Vec3f at = rider.machine.body.pos, ahead = rider.machine.body.axes.x, left = rider.machine.body.axes.y;
            const Vec3f eye = RR_vec3Add(at, RR_vec3Add(RR_vec3Scale(ahead, 0.6f), RR_vec3Scale(left, id.index % 2 == 0 ? 2.3f : -2.3f)));
            savePicture(lookFrom(drawing, ride, {eye.x, eye.y, eye.z + 0.6f}, {at.x, at.y, at.z + 0.3f}), std::format("{}/rider_{}_{:02}_{}.ppm", folder, when, id.index, rider.model.empty() ? "usual" : rider.model.text().substr(rider.model.text().find(':') + 1)));
        }
        ride.waitForStart();
        ride.go(7);
    }
    useWorlds(drawing, {});
}

// Every race on every map of some mods: whether the computer's riders get along there, with a picture of each.
void lookAtMaps(Drawing& drawing, const std::string& folder, const fs::path& mods_folder, const std::string& only) {
    std::vector<std::string> problems;
    const std::vector<Mod> mods = readMods(mods_folder, problems);
    for (const std::string& problem : problems) {
        std::printf("      %s\n", problem.c_str());
    }
    for (const ModMap& map : mapsOf(mods)) {
        if (!only.empty() && map.id.text().find(only) == std::string::npos) {
            continue;
        }
        const Uint64 start = SDL_GetTicks();
        const bool is_loaded = useWorlds(drawing, {}, &map);
        expect(is_loaded, map.id.text().c_str());
        std::printf("      in %llu ms\n", SDL_GetTicks() - start);
        for (std::size_t number = 0; is_loaded && number < map.file.races.size(); number++) {
            const TextId track = mapTrackId(map.id, number);
            if (drawing.assets.tracks.find(track) == nullptr) {
                expect(false, (track.text() + " can't be ridden").c_str());
                continue;
            }
            RaceChoices choices = choose(track.text().c_str());
            choices.mode = map.file.races[number].is_loop ? GameMode::THREE_LAPS : GameMode::THRASH;
            choices.computer_riders.count = 9;
            LocalRace race(drawing.assets, choices, {}, 1, mods);
            struct Way {
                Vec3f place;
                float ridden = 0, lowest = 1e9f;
                int standing = 0;
            };
            std::vector<Way> ways(race.world().riders.size());  // the riders stay in the same order, and police may join behind them
            std::map<std::pair<int, int>, int> stood;  // seconds, by squares of 8 metres
            std::vector<RideEvent> events;
            constexpr int SECONDS = 90;
            const int steps = race.world().rules.steps_per_second;
            for (int i = 0; i < SECONDS * steps; i++) {
                events.clear();
                race.step({}, events);
                if (i % steps != 0) {
                    continue;
                }
                std::size_t place = 0;
                for (const auto [id, rider] : race.world().riders) {
                    if (place == ways.size()) {
                        break;
                    }
                    Way& way = ways[place++];
                    const Vec3f now = rider.machine.body.pos;
                    const float gone = i == 0 ? 0 : RR_vec3Distance(now, way.place);
                    way.ridden += gone;
                    if (gone < 1 && i > 5 * steps) {
                        way.standing++;
                        stood[{static_cast<int>(std::floor(now.x / 8)), static_cast<int>(std::floor(now.y / 8))}]++;
                    }
                    way.lowest = std::min(way.lowest, now.z);
                    way.place = now;
                }
            }
            std::printf("      %s: metres in %d s (seconds standing, lowest place):", map.file.races[number].name.c_str(), SECONDS);
            std::size_t place = 0;
            for (const auto [id, rider] : race.world().riders) {
                if (place == ways.size()) {
                    break;
                }
                const Way& way = ways[place++];
                if (rider.control == RiderControl::COMPUTER) {
                    std::printf(" %.0f%s (%d, %.0f)", static_cast<double>(way.ridden), rider.info.finished ? "!" : "", way.standing, static_cast<double>(way.lowest));
                }
            }
            std::vector<std::pair<int, std::pair<int, int>>> worst;
            for (const auto& [square, seconds] : stood) {
                worst.push_back({seconds, square});
            }
            std::ranges::sort(worst, std::ranges::greater());
            std::printf("; they stood most at");
            for (std::size_t i = 0; i < std::min<std::size_t>(worst.size(), 4); i++) {
                std::printf(" %d %d (%d s)", worst[i].second.first * 8 + 4, worst[i].second.second * 8 + 4, worst[i].first);
            }
            std::printf("\n");
            Hands ride(drawing, choices, folder, 60, {}, {}, nullptr, mods);
            const std::string name = folder + "/" + map.id.text().substr(map.id.text().find(':') + 1) + "_" + std::to_string(number + 1);
            ride.go(3);
            savePicture(ride.look(1280, 720), name + "_start.ppm");
            ride.key(SDL_SCANCODE_UP, true);
            ride.go(12);
            savePicture(ride.look(1280, 720), name + "_later.ppm");
        }
        useWorlds(drawing, {});
    }
}

int main(int argc, char** argv) {
    if (argc < 3) {
        std::printf("ride_test ROM FOLDER [RACES]\n");
        return 1;
    }
    const std::string folder = argv[2];
    fs::create_directories(folder);
    FILE* ignored = nullptr;
    if (freopen_s(&ignored, (folder + "/output.txt").c_str(), "w", stdout) != 0) {
        return 1;
    }
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    installCrashHandler({fs::path(folder) / "crashes", "ride_test", "", ""});
    LogWatch log;
    loadLanguages(std::string(PORT_FOLDER) + "/lang");
    SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy");
    SDL_SetHint(SDL_HINT_QUIT_ON_LAST_WINDOW_CLOSE, "0");
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
        std::printf("no SDL: %s\n", SDL_GetError());
        return 1;
    }
    startWatchdog(10);
    testInput();
    testDeviceInUse();
    testOwnLayouts();
    testRightStick();
    {
        Settings settings = Hands::startSettings();
        settings.rom_path = argv[1];
        std::string problem;
        const Uint64 before = SDL_GetTicks();
        const std::unique_ptr<Drawing> drawing = startDrawing(settings, problem);
        if (!drawing) {
            std::printf("no drawing: %s\n", problem.c_str());
            return 1;
        }
        silentSound().load(argv[1]);
        silentSound().waitUntilLoaded();
        std::printf("      %s, ready after %llu ms\n", drawing->renderer->cardName().c_str(), SDL_GetTicks() - before);
        if (argc > 3 && std::string(argv[3]) == "online") {
            testOnline(*drawing, folder);
            testOnlineSplit(*drawing, folder);
            stopWatchdog();
            return finishTest("ride_test");
        }
        if (argc > 3 && std::string(argv[3]) == "feel") {
            testRedoneSteps(*drawing, folder);
            testLeaning(*drawing, folder);
            testWheelies(*drawing);
            testDelay(*drawing, folder);
            testEventsOnce(*drawing, folder);
            stopWatchdog();
            return finishTest("ride_test");
        }
        if (argc > 3 && std::string(argv[3]) == "demo") {
            testDemo(*drawing, folder);
            expect(drawing->renderer->stats().validation_messages == 0 && log.problems() == 0, "nothing in the log");
            stopWatchdog();
            return finishTest("ride_test");
        }
        const std::string part = argc > 3 ? argv[3] : "";
        if (part == "map" && argc > 4) {
            testModMap(*drawing, folder, argv[4]);
            expect(drawing->renderer->stats().validation_messages == 0 && log.problems() == 0, "nothing in the log");
            stopWatchdog();
            return finishTest("ride_test");
        }
        if (part == "maps" && argc > 4) {
            lookAtMaps(*drawing, folder, argv[4], argc > 5 ? argv[5] : "");
            expect(drawing->renderer->stats().validation_messages == 0 && log.problems() == 0, "nothing in the log");
            stopWatchdog();
            return finishTest("ride_test");
        }
        if (part == "rider_voices" && argc > 4) {
            listenToRiders(*drawing, argv[4], argc > 5 ? argv[5] : "");
            stopWatchdog();
            expect(log.problems() == 0, "nothing in the log");
            return finishTest("ride_test");
        }
        if (part == "rider_models") {
            argc > 4 ? lookAtRiders(*drawing, folder, argv[4]) : testRiderModels(*drawing, folder);
            stopWatchdog();
            expect(drawing->renderer->stats().validation_messages == 0 && log.problems() == 0, "nothing in the log");
            return finishTest("ride_test");
        }
        if (part == "pack") {
            testPackAtDusk(*drawing, folder);
            testLampsBehindPack(*drawing, folder);
            stopWatchdog();
            expect(log.problems() == 0, "nothing in the log");
            return finishTest("ride_test");
        }
        if (part == "single_lights") {
            testSingleLights(*drawing, folder);
            testLightPlaces(*drawing, folder);
            testDarkBlinkers(*drawing, folder);
            testLoosePieces(*drawing, folder);
            stopWatchdog();
            expect(log.problems() == 0, "nothing in the log");
            return finishTest("ride_test");
        }
        if (part == "lamps") {
            testLights(*drawing, folder);
            testHills(*drawing, folder);
            testSignals(*drawing, folder);
            stopWatchdog();
            expect(log.problems() == 0, "nothing in the log");
            return finishTest("ride_test");
        }
        if (part == "world_drawing") {
            testWorldDrawing(*drawing, folder);
            testDrawingCost(*drawing, folder);
            stopWatchdog();
            expect(drawing->renderer->stats().validation_messages == 0 && log.problems() == 0, "nothing in the log");
            return finishTest("ride_test");
        }
        if (part == "halos") {
            testHalo(*drawing);
            testBlinkers(*drawing, folder);
            testPoliceHalos(*drawing, folder);
            testStreetHalos(*drawing, folder);
            stopWatchdog();
            expect(drawing->renderer->stats().validation_messages == 0 && log.problems() == 0, "nothing in the log");
            return finishTest("ride_test");
        }
        if (part == "arrows") {
            testArrows(*drawing, folder);
            stopWatchdog();
            return finishTest("ride_test");
        }
        if (part == "races") {
            testOwnRace(*drawing, folder);
            stopWatchdog();
            expect(drawing->renderer->stats().validation_messages == 0 && log.problems() == 0, "nothing in the log");
            return finishTest("ride_test");
        }
        if (part == "named_parts") {
            testNamedParts(*drawing, folder);
            stopWatchdog();
            expect(drawing->renderer->stats().validation_messages == 0 && log.problems() == 0, "nothing in the log");
            return finishTest("ride_test");
        }
        if (part == "world") {
            std::atomic<int> problems = 0;
            const auto listener = addLogListener([&](const LogRecord& record) { problems += record.level >= LOG_LEVEL_WARNING && record.text.find("park:model_gone") == std::string_view::npos ? 1 : 0; });
            testWorld(*drawing, folder);
            stopWatchdog();
            removeLogListener(listener);
            expect(drawing->renderer->stats().validation_messages == 0 && problems == 0, "nothing in the log but the model that is gone");
            return finishTest("ride_test");
        }
        if (part == "cars") {
            testAllCars(*drawing, folder);
            stopWatchdog();
            expect(drawing->renderer->stats().validation_messages == 0 && log.problems() == 0, "nothing in the log");
            return finishTest("ride_test");
        }
        if (part == "animation") {
            testMadeAnimation(*drawing, folder);
            stopWatchdog();
            expect(drawing->renderer->stats().validation_messages == 0 && log.problems() == 0, "nothing in the log");
            return finishTest("ride_test");
        }
        if (part == "wrecked") {
            testWrecked(*drawing, folder);
            stopWatchdog();
            expect(drawing->renderer->stats().validation_messages == 0 && log.problems() == 0, "nothing in the log");
            return finishTest("ride_test");
        }
        if (part == "replay") {
            testReplay(*drawing, folder);
            testNewLetters(*drawing, folder);
            stopWatchdog();
            expect(drawing->renderer->stats().validation_messages == 0 && log.problems() == 0, "nothing in the log");
            return finishTest("ride_test");
        }
        if (part == "mod_sounds") {
            testModSounds(*drawing, folder, argv[1]);
            stopWatchdog();
            expect(log.problems() == 0, "nothing in the log");
            return finishTest("ride_test");
        }
        if (part == "replacing") {
            testReplacing(*drawing, folder);
            stopWatchdog();
            expect(log.problems() == 0, "nothing in the log");
            return finishTest("ride_test");
        }
        if (part == "own_music") {
            testOwnMusic(folder, argv[1]);
            stopWatchdog();
            return finishTest("ride_test");
        }
        if (part == "roam") {
            testFreeRoam(*drawing, folder);
            stopWatchdog();
            expect(drawing->renderer->stats().validation_messages == 0 && log.problems() == 0, "nothing in the log");
            return finishTest("ride_test");
        }
        if (part == "slow") {
            testSlowMotion(*drawing, folder);
            stopWatchdog();
            return finishTest("ride_test");
        }
        if (part == "speed") {
            testSpeed(*drawing, folder);
            stopWatchdog();
            return finishTest("ride_test");
        }
        if (part == "clouds") {
            testNewClouds(*drawing, folder);
            stopWatchdog();
            expect(drawing->renderer->stats().validation_messages == 0 && log.problems() == 0, "nothing in the log");
            return finishTest("ride_test");
        }
        if (part == "light" || part == "weather" || part == "debug") {
            part == "light" ? (testLight(*drawing, folder), testShadowsFromHigh(*drawing, folder)) : part == "weather" ? testWeather(*drawing, folder) : testDebugPanel(*drawing, folder);
            stopWatchdog();
            expect(log.problems() == 0, "nothing in the log");
            return finishTest("ride_test");
        }
        if (argc > 3 && std::string(argv[3]) == "ends") {
            testRace(*drawing, folder);
            testResultWindows(*drawing, folder);
            testFinish(*drawing, folder);
            stopWatchdog();
            return finishTest("ride_test");
        }
        if (argc > 3 && std::string(argv[3]) == "ui") {
            testEventsOnce(*drawing, folder);
            testScriptPictures(*drawing, folder);
            testHudCost(*drawing, folder);
            testResultWindows(*drawing, folder);
            expect(log.problems() == 0, "nothing in the log");
            testScriptMenus(*drawing, folder);
            expect(log.takeProblems() > 0 && drawing->renderer->stats().validation_messages == 0, "the log tells of the broken scripts");
            stopWatchdog();
            return finishTest("ride_test");
        }
        if (argc > 3 && std::string(argv[3]) == "hud") {
            testHudStates(*drawing, folder);
            testFightPictures(*drawing, folder);
            testHudShapes(*drawing, folder);
            testHudRaces(*drawing, folder);
            testHudCost(*drawing, folder);
            stopWatchdog();
            expect(drawing->renderer->stats().validation_messages == 0 && log.problems() == 0, "nothing in the log");
            return finishTest("ride_test");
        }
        if (argc > 3 && std::string(argv[3]) == "new_hud") {
            testNewHudPictures(*drawing, folder);
            testNewLetters(*drawing, folder);
            stopWatchdog();
            expect(drawing->renderer->stats().validation_messages == 0 && log.problems() == 0, "nothing in the log");
            return finishTest("ride_test");
        }
        if (argc > 3 && std::string(argv[3]) == "fight") {
            testFightPictures(*drawing, folder);
            testRedoneSteps(*drawing, folder);
            testRumble(*drawing, folder);
            stopWatchdog();
            expect(drawing->renderer->stats().validation_messages == 0 && log.problems() == 0, "nothing in the log");
            return finishTest("ride_test");
        }
        if (part == "mouse") {
            testMouseLook(*drawing, folder);
            testEndList(*drawing, folder);
            stopWatchdog();
            expect(drawing->renderer->stats().validation_messages == 0 && log.problems() == 0, "nothing in the log");
            return finishTest("ride_test");
        }
        if (argc > 3 && std::string(argv[3]) == "rumble") {
            testRumble(*drawing, folder);
            testStickCamera(*drawing, folder);
            testSettingsKey(*drawing, folder);
            testFourLayouts(*drawing, folder);
            stopWatchdog();
            expect(drawing->renderer->stats().validation_messages == 0 && log.problems() == 0, "nothing in the log");
            return finishTest("ride_test");
        }
        if (argc > 3 && std::string(argv[3]) == "sound") {
            testSound(*drawing, folder, argv[1]);
            testRaceSounds(*drawing, folder, argv[1]);
            testSoundsOnce(*drawing, folder);
            testSoundsEverywhere(*drawing, folder);
            stopWatchdog();
            expect(drawing->renderer->stats().validation_messages == 0 && log.problems() == 0, "nothing in the log");
            return finishTest("ride_test");
        }
        if (argc > 3 && std::string(argv[3]) == "listen") {
            writeRaceSounds(*drawing, folder, argv[1]);
            stopWatchdog();
            return finishTest("ride_test");
        }
        if (argc > 3 && std::string(argv[3]) == "menus") {
            testResultWindows(*drawing, folder);
            testEndScreen(*drawing, folder);
            testEndTwice(*drawing, folder);
            testScriptMenus(*drawing, folder);
            testFinish(*drawing, folder);
            testOnline(*drawing, folder);
            stopWatchdog();
            return finishTest("ride_test");
        }
        if (argc > 3 && std::string(argv[3]) == "big_game") {
            testBigGameRace(*drawing);
            stopWatchdog();
            expect(log.problems() == 0, "nothing in the log");
            return finishTest("ride_test");
        }
        if (argc > 3 && std::string(argv[3]) == "riders") {
            testComputerRiders(*drawing, folder);
            stopWatchdog();
            expect(drawing->renderer->stats().validation_messages == 0 && log.problems() == 0, "nothing in the log");
            return finishTest("ride_test");
        }
        if (argc > 3 && std::string(argv[3]) == "traffic") {
            if (argc > 4) {  // with the looks that mods in this folder give the vehicles
                std::vector<std::string> problems;
                useReplacements(*drawing, orderMods(readMods(argv[4], problems), problems));
                expect(problems.empty(), "the mods are read");
            }
            testTraffic(*drawing, folder);
            stopWatchdog();
            expect(drawing->renderer->stats().validation_messages == 0 && log.problems() == 0, "nothing in the log");
            return finishTest("ride_test");
        }
        if (argc > 3 && std::string(argv[3]) == "people") {
            testPeoplePictures(*drawing, folder);
            stopWatchdog();
            expect(drawing->renderer->stats().validation_messages == 0 && log.problems() == 0, "nothing in the log");
            return finishTest("ride_test");
        }
        if (argc > 3 && std::string(argv[3]) == "police") {
            testPolicePictures(*drawing, folder);
            testPoliceLights(*drawing, folder);
            stopWatchdog();
            expect(drawing->renderer->stats().validation_messages == 0 && log.problems() == 0, "nothing in the log");
            return finishTest("ride_test");
        }
        if (argc > 3 && std::string(argv[3]) == "worn") {
            testAttachmentPictures(*drawing, folder);
            testAttachmentsOnline(*drawing, folder);
            stopWatchdog();
            expect(drawing->renderer->stats().validation_messages == 0 && log.problems() == 0, "nothing in the log");
            return finishTest("ride_test");
        }
        if (argc > 3 && std::string(argv[3]) == "aspect") {
            testAspectRatios(*drawing, folder);
            stopWatchdog();
            expect(drawing->renderer->stats().validation_messages == 0 && log.problems() == 0, "nothing in the log");
            return finishTest("ride_test");
        }
        if (argc > 3 && std::string(argv[3]) == "controls") {
            testStickCamera(*drawing, folder);
            testSettingsKey(*drawing, folder);
            testFourLayouts(*drawing, folder);
            stopWatchdog();
            expect(drawing->renderer->stats().validation_messages == 0 && log.problems() == 0, "nothing in the log");
            return finishTest("ride_test");
        }
        if (argc > 3 && std::string(argv[3]) == "window") {
            testProgramWindow(*drawing, folder);
            stopWatchdog();
            expect(drawing->renderer->stats().validation_messages == 0 && log.problems() == 0, "nothing in the log");
            return finishTest("ride_test");
        }
        if (argc > 3 && std::string(argv[3]) == "smooth") {
            testSmoothPictures(*drawing, folder);
            stopWatchdog();
            return finishTest("ride_test");
        }
        const bool is_part = argc > 3 && std::string(argv[3]) == "rides";
        testRace(*drawing, folder);
        testPictureRates(*drawing, folder);
        testEventsOnce(*drawing, folder);
        testScriptPictures(*drawing, folder);
        testHudCost(*drawing, folder);
        testResultWindows(*drawing, folder);
        testEndScreen(*drawing, folder);
        testEndTwice(*drawing, folder);
        expect(log.problems() == 0, "no warnings and errors in the log so far");
        testScriptMenus(*drawing, folder);
        expect(log.takeProblems() > 0, "the log tells of the broken scripts");
        if (!is_part) {
            testSmoothPictures(*drawing, folder);
            testRedoneSteps(*drawing, folder);
            testLeaning(*drawing, folder);
            testWheelies(*drawing);
            testDelay(*drawing, folder);
        }
        testFinish(*drawing, folder);
        testPlayers(*drawing, folder);
        testFightPictures(*drawing, folder);
        testProgramWindow(*drawing, folder);
        testOnline(*drawing, folder);
        testOnlineSplit(*drawing, folder);
        testAttachmentPictures(*drawing, folder);
        testAttachmentsOnline(*drawing, folder);
        testMouseRide(*drawing, folder);
        testReplay(*drawing, folder);
        testSlowMotion(*drawing, folder);
        testRumble(*drawing, folder);
        testStickCamera(*drawing, folder);
        testSettingsKey(*drawing, folder);
        testFourLayouts(*drawing, folder);
        testAspectRatios(*drawing, folder);
        testPoliceLights(*drawing, folder);
        testBigGameRace(*drawing);
        testComputerRiders(*drawing, folder);
        testTraffic(*drawing, folder);
        testPeoplePictures(*drawing, folder);
        testPolicePictures(*drawing, folder);
        testSound(*drawing, folder, argv[1]);
        testRaceSounds(*drawing, folder, argv[1]);
        testSoundsOnce(*drawing, folder);
        testSoundsEverywhere(*drawing, folder);
        testTracks(*drawing, folder);
        testMemory(*drawing, folder, argc > 3 && !is_part ? std::atoi(argv[3]) : 16);
        std::printf("      %d messages of the validation layer\n", drawing->renderer->stats().validation_messages);
        expect(drawing->renderer->stats().validation_messages == 0, "the validation layer has nothing to say");
    }
    stopWatchdog();
    expect(log.problems() == 0, "no warnings and errors in the log");
    SDL_Quit();
    return finishTest("ride_test");
}
