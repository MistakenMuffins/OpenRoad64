// A race in its windows: moves it on in fixed steps, draws it as often as the screen can, and has the menus around it.
//
// The physics needs its long steps, 25 a second, but nobody should feel them. So a step is done as soon as its time begins,
// with what the players hold then, and the pictures glide to where it ends. When a player does something else on the way,
// the same step is done again and the pictures glide to the new end. What counts in the end is what he did until the step's
// time was over, so the race goes exactly as if each step had been done once.
//
//     LocalRace race(drawing->assets, choices, settings.bugs);
//     RaceEnd end = runRace(*drawing, race, ui, settings, settings_path, choices, window, sound);
#pragma once

#include <SDL3/SDL.h>

#include <array>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "debug_panel.hpp"
#include "game/physics/ground.hpp"
#include "letter_pictures.hpp"
#include "menu/game_ui.hpp"
#include "program/drawing.hpp"
#include "program/game_sound.hpp"
#include "program/mod_models.hpp"
#include "race_driver.hpp"
#include "race_input.hpp"
#include "race_menu.hpp"
#include "race_pictures.hpp"
#include "race_sound/cue_sounds.hpp"
#include "race_sound/race_sounds.hpp"
#include "race_view/race_view.hpp"
#include "race_view/running_lights.hpp"
#include "race_view/weather_show.hpp"
#include "race_window.hpp"
#include "replay_bar.hpp"
#include "settings/race_choices.hpp"
#include "taken_from_view.hpp"

// What the end of a race needs of the program. While the crashes are watched there is no RaceScreen for the race itself, so what the
// next one has to know is here.
struct RaceFinale {
    std::function<void(Replay replay)> keep;  // the race, as soon as it is over
    bool has_begun = false;                   // the scripts know that it is over, and the replay is kept
};

class RaceScreen {
public:
    // The first player rides in `window`, in which nothing else may draw meanwhile. If each has a window, the others get new
    // ones on the same screen. Without `window` all are new. All of these have to stay. What the players change in `choices`
    // counts for the next race, but their devices also for this one.
    RaceScreen(Drawing& drawing, RaceDriver& driver, GameUi& ui, Settings& settings, std::string settings_path, RaceChoices& choices, SDL_Window* window, GameSound& sound,
               RaceFinale* finale = nullptr);
    ~RaceScreen();
    RaceScreen(const RaceScreen&) = delete;
    RaceScreen& operator=(const RaceScreen&) = delete;

    void handleEvent(const SDL_Event& event);
    // The steps that are due by then, and a picture. The time is SDL_GetTicksNS()'s.
    DrawResult draw(Uint64 now_ns);

    bool hasWindows() const { return m_has_windows; }
    bool isDone() const { return m_is_done; }
    bool hasEnded() const { return m_has_ended; }  // by itself: nobody left it before
    bool wantsCrashes() const { return m_wants_crashes; }  // to be watched now, and then this end of the race again
    bool wantsQuit() const { return m_wants_quit; }  // the whole program is to end

    // For the test.
    void moveOn(Uint64 now_ns);
    Frame frame(std::size_t window, int width = 0, int height = 0);  // stays right until the next one
    std::span<const std::unique_ptr<RaceWindow>> windows() const { return m_windows; }
    DebugPanel* debugPanel() { return m_debug.get(); }
    RaceMenu* menu() { return m_menu.get(); }
    const RaceDriver& driver() const { return m_driver; }
    bool isRaceOver() const;
    static SDL_FRect pauseButtonRect(float width);

private:
    void openWindows(SDL_Window* existing);
    void begin();  // the pictures of a race that has just started
    bool isShow() const { return m_choices.demo || m_replay != nullptr; }  // nobody rides here, one only looks on
    void updateReplay(Uint64 now_ns);
    void handleReplayEvent(const SDL_Event& event, const RaceWindow* window);
    void placeAround();  // for its track
    void addStandingLights(std::uint32_t number, const TextId& model, const Vec3f& place, const Quat& rotation, const Vec3f& scale = {1, 1, 1});
    void startClock(Uint64 now_ns);
    void openMenuIfFocusLost();
    float standStill(Uint64 now_ns, float seconds);
    void rideOn(Uint64 now_ns);
    void takeStep(Uint64 now_ns);
    Uint64 stepNs() const;
    float timeSpeed() const;
    void step();
    RiderId riderFor(std::size_t player);  // whom his view shows
    bool isWatching(std::size_t player) const;
    bool canWatchOthers() const;
    void watchNext(std::size_t player, int direction);
    void redoIfChanged();  // the last step, if a player does something else by now
    struct LightsNotice {
        std::string text;
        Uint64 end = 0;  // shown until then
    };
    bool isInMenu(std::size_t player) const;  // what he presses is for a menu or the debug panel, not for his bike
    std::vector<RiderInput> inputs() const;
    void takeModInputs();  // the buttons that this race's mods have added
    Ground ground() const { return {m_drawing.assets.world, m_driver.world().content.ride_tuning.surfaces}; }
    float raceSeconds() const;
    void tellEvents();  // those of the last step, once that is certain
    bool mayRumble() const;
    void feel(const std::vector<RideEvent>& events);  // shakes the gamepads that the players ride with
    void stopRumble(bool all);  // of all gamepads, or of those that nobody rides with any more
    enum class Wish { NONE, GO_ON, RESTART, LEAVE, QUIT, SETTINGS, DEBUG, CRASHES };
    void setActions();  // what the menus' scripts can do here
    std::unique_ptr<RaceMenu> makeMenu(RaceWindow& window);
    void openMenu(int player, const char* id = "base:pause");
    void placeMenu(int player);  // empty so far
    bool openSettings(const SDL_Event& event, const RaceWindow* window);
    void openDebug(int player, bool has_keys);
    void closeDebug();
    bool toggleDebug(const SDL_Event& event);
    bool switchLights(const SDL_Event& event);
    LightsNotice lightsNotice(bool is_on) const;
    void noticeOwnLights();  // after a step, or after it was done again
    bool handleDebugEvent(const SDL_Event& event, const RaceWindow* window);
    void debugKeysChanged();  // the race stands still from now on, or goes on
    bool showsDebug() const { return m_debug && !m_menu; }
    bool isDebugWithKeys() const { return showsDebug() && m_debug->hasKeys(); }
    bool isTyping() const;  // to the others: then the player rides on, but without the keyboard
    void closeMenu(bool brings_music_back = true);
    void showEnd();
    void endDemoInTime();
    void handleDemoEvent(const SDL_Event& event);
    void chooseDemoCamera();
    bool handleSystemEvent(const SDL_Event& event);
    void closeGamepad(SDL_JoystickID gamepad);
    bool isForOpenMenu(const SDL_Event& event, const RaceWindow* window) const;
    void handleOpenMenuEvent(const SDL_Event& event, const RaceWindow* window);
    void handleRideEvent(const SDL_Event& event, RaceWindow* window);
    bool showsPauseButton() const;
    void clickRide(const SDL_MouseButtonEvent& click, RaceWindow& window);
    void handleMenuEvent(RaceMenu& menu, const SDL_Event& event);
    void applySettings();
    void applyControls();
    void openMenuIfItStops(int player);
    void showSky(float seconds);  // the time of day and the weather
    void showStandingLights(float darkness);  // of the lamps, signals and windows beside the roads
    void lookAround(float seconds);
    bool watchesWithMouse() const;
    bool hasMouseInRide() const;  // it turns a camera now, and there is no pointer
    void catchMouse(bool may_have_it);
    void moveCamera(void (*move)(RaceCamera& camera, int direction), int direction);
    RaceWindow* windowOf(const SDL_Event& event);
    bool isStopped() const { return (((m_menu && !m_shows_end) || isDebugWithKeys()) && m_driver.canStop()) || (m_replay != nullptr && m_replay->isPaused()); }
    std::optional<Vec3f> shownPlace(RiderId id) const;  // of a rider's bike, in the picture
    std::optional<Vec3f> shownPlace(VehicleId id) const;
    std::optional<Vec3f> shownPlace(PersonId id) const;
    std::optional<Vec3f> shownPlace(ObjectId id) const;
    // What scripts draw into the world, for each view. They may move its camera, so this comes before m_show->draw.
    std::vector<WorldDrawList> drawWorld();
    void addParticles();  // of scripts
    CueSounds::Places shownPlaces() const;
    bool sitsIn(const RaceView& view, VehicleId vehicle, ObjectId object) const;  // its player, in one of the two
    void hear(Uint64 now_ns);  // the music, from where the players listen, and from where the sounds come
    void drawOver(RaceWindow& window, std::size_t number, OverlayPainter& painter);
    void drawHud(std::size_t window, float width, OverlayPainter& painter);

    Drawing& m_drawing;
    RaceDriver& m_driver;
    ReplayRace* const m_replay;  // m_driver, if it is one
    GameUi& m_ui;
    GameSound& m_sound;
    Settings& m_settings;
    const std::string m_settings_path;
    RaceChoices& m_next_choices;
    RaceChoices m_choices;  // of this race
    Controls m_controls;    // of those who ride in it
    LetterPictures m_letters;
    RacePictures m_pictures;
    std::vector<std::unique_ptr<RaceWindow>> m_windows;
    RaceInput m_input;
    SDL_FPoint m_watcher_way = {};  // that the mouse has gone in a replay, for the camera
    std::vector<SDL_JoystickID> m_shaken;  // gamepads that may still rumble
    std::optional<ModModels> m_mod_models;  // from the first race here that has some; the mods stay the same
    bool m_has_effects = false;             // the mods do
    std::vector<Mod> m_drawn_mods;          // those with a ui.lua, until m_mod_models has them
    std::optional<RaceShow> m_show;
    std::vector<RaceView> m_views;  // by player
    // Whoever is wrecked or busted, or has come too late online, watches the others. Not in the Big Game: there it is over then.
    struct Watch {
        std::optional<RiderId> rider;  // nothing: his own
        float seconds_out = 0;         // since the shown one can't ride any more
        int steer = 0;                 // of the last step: -1 left, 1 right
    };
    std::vector<Watch> m_watches;  // by player
    Scene m_around;                 // the world that stands around the race
    StandingParts m_standing_parts;  // of it
    TakenFromView m_taken;           // from it, by mods
    PartClock m_part_clock;
    struct StandingLights {
        RunningLights lights;
        LitThing thing;  // that they are on
        std::uint32_t number = 0;  // see RoadThings
    };
    std::vector<StandingLights> m_standing_lights;
    struct StandingEmitters {
        RaceShow::Emitting what;
        std::uint32_t number = 0;  // see RoadThings
    };
    std::vector<StandingEmitters> m_standing_emitters;
    WeatherShow m_weather;
    float m_rain_slant = 1;  // RaceLook::rain_slant
    RaceActions m_actions;
    Wish m_wish = Wish::NONE;  // what a script wants; done when it has ended
    std::unique_ptr<RaceMenu> m_menu;
    int m_menu_player = 0;
    std::optional<ReplayBar> m_replay_bar;
    bool m_was_paused = false;  // the replay
    std::unique_ptr<DebugPanel> m_debug;  // behind a menu it stays, but isn't shown
    bool m_moves_camera = false;                       // the player does, in the menu
    RaceSounds m_race_sounds;
    CueSounds m_race_cues;               // the same for what mods want in the race
    std::vector<RideEvent> m_events;     // of the last step
    std::vector<RiderInput> m_inputs;    // that it was done with
    bool m_can_change = false;           // its time isn't over

    std::uint32_t m_race_number = 0;  // as the driver counts
    TextId m_track;                   // for which m_around is
    Uint64 m_step_ns = 0;      // how long a step is
    Uint64 m_last_ns = 0;      // the last picture
    Uint64 m_next_step_ns = 0;
    float m_part_of_step = 1;  // how far the picture is between the last two steps
    Uint64 m_click_ns = 0;     // when the ride was last clicked: that shows the cursor and the pause button
    bool m_lost_focus = false;
    bool m_vsync = true;
    bool m_has_windows = false;
    bool m_is_in_program_window = false;  // and in no other
    bool m_is_done = false;
    bool m_has_ended = false;
    bool m_shows_end = false;  // the race goes on behind it, and its menu is everybody's
    bool m_wants_crashes = false;
    RaceFinale m_own_finale;
    RaceFinale& m_finale;
    LightsNotice m_lights_notice;  // what switchLights() did, or why it can't
    std::array<LightsNotice, MAX_SCREEN_PLAYERS> m_own_lights_notices;  // of those who have switched the ones of their own bikes
    std::array<bool, MAX_SCREEN_PLAYERS> m_had_lights = {};  // their own bikes before the last step
    int m_demo_camera = 0;  // which of its two; the next demo begins with the other one
    bool m_wants_quit = false;
    Uint64 m_frames_since = 0;
    int m_frames = 0, m_frame_rate = 0;
};

enum class RaceEnd {
    LEFT,     // back to the launcher
    ENDED,    // the same, but the race was over
    CRASHES,  // it was over, and the player wants to watch its crashes; then this again, with the same driver and finale
    QUIT,
    NO_WINDOW,
    LOST,  // the graphics card stopped working
};

// Shows it until the player leaves.
RaceEnd runRace(Drawing& drawing, RaceDriver& driver, GameUi& ui, Settings& settings, const std::string& settings_path, RaceChoices& choices, SDL_Window* window,
                GameSound& sound, RaceFinale* finale = nullptr);
