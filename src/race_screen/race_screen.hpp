// A race in its windows: moves it on in fixed steps, draws it as often as the screen can, and has the menus around it.
//
// The physics needs its long steps, 25 a second, but nobody should feel them. So a step is done as soon as its time begins,
// with what the players hold then, and the pictures glide to where it ends. When a player does something else on the way,
// the same step is done again and the pictures glide to the new end. What counts in the end is what he did until the step's
// time was over, so the race goes exactly as if each step had been done once.
//
//     LocalRace race(drawing->assets, choices, settings.bugs);
//     RaceEnd end = runRace(*drawing, race, settings, settings_path, choices, launcher_window);
#pragma once

#include <SDL3/SDL.h>

#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "drawing.hpp"
#include "letter_pictures.hpp"
#include "race_choices.hpp"
#include "race_driver.hpp"
#include "race_input.hpp"
#include "race_menu.hpp"
#include "race_view/race_view.hpp"
#include "race_window.hpp"

class RaceScreen {
public:
    // The new windows open where `near` is. All of these have to stay.
    RaceScreen(Drawing& drawing, RaceDriver& driver, Settings& settings, std::string settings_path, const RaceChoices& choices, SDL_Window* near);
    ~RaceScreen();
    RaceScreen(const RaceScreen&) = delete;
    RaceScreen& operator=(const RaceScreen&) = delete;

    void handleEvent(const SDL_Event& event);
    // The steps that are due by then, and a picture. The time is SDL_GetTicksNS()'s.
    DrawResult draw(Uint64 now_ns);

    bool hasWindows() const { return m_has_windows; }
    bool isDone() const { return m_is_done; }
    bool wantsQuit() const { return m_wants_quit; }  // the whole program is to end

    // For the test.
    void moveOn(Uint64 now_ns);
    Frame frame(std::size_t window, int width = 0, int height = 0);  // stays right until the next one
    std::span<const std::unique_ptr<RaceWindow>> windows() const { return m_windows; }
    RaceMenu* menu() { return m_menu ? &*m_menu : nullptr; }
    const RaceDriver& driver() const { return m_driver; }
    bool showsResults() const;
    static SDL_FRect pauseButtonRect(float width);

private:
    void openWindows(SDL_Window* near);
    void begin();  // the pictures of a race that has just started
    void placeAround();  // for its track
    void step();
    void redoIfChanged();  // the last step, if a player does something else by now
    std::vector<RiderInput> inputs() const;
    float raceSeconds() const;
    void feel(const std::vector<RideEvent>& events);  // shakes the gamepads
    void openMenu(int player);
    void closeMenu();
    void takeMenuWish();
    void applySettings();
    void handleResultEvent(const SDL_Event& event);
    void openMenuIfItStops(int player);
    RaceWindow* windowOf(const SDL_Event& event);
    bool isStopped() const { return m_menu && m_driver.canStop(); }
    void drawOver(RaceWindow& window, std::size_t number, OverlayPainter& painter);

    Drawing& m_drawing;
    RaceDriver& m_driver;
    Settings& m_settings;
    const std::string m_settings_path;
    const RaceChoices m_choices;
    LetterPictures m_letters;
    std::vector<std::unique_ptr<RaceWindow>> m_windows;
    RaceInput m_input;
    std::optional<RaceShow> m_show;
    std::vector<RaceView> m_views;  // by player
    Scene m_around;                 // the world that stands around the race
    std::optional<RaceMenu> m_menu;
    int m_menu_player = 0;
    std::vector<RideEvent> m_events;     // of the last step
    std::vector<RiderInput> m_inputs;    // that it was done with
    bool m_can_change = false;           // its time isn't over

    std::uint32_t m_race_number = 0;  // as the driver counts
    TextId m_track;                   // for which m_around is
    Uint64 m_step_ns = 0;      // how long a step is
    Uint64 m_last_ns = 0;      // the last picture
    Uint64 m_next_step_ns = 0;
    float m_part_of_step = 1;  // how far the picture is between the last two steps
    Uint64 m_results_ns = 0;   // since when they are shown; 0: not yet
    Uint64 m_mouse_ns = 0;     // when it was last moved
    bool m_lost_focus = false;
    bool m_vsync = true;
    bool m_has_windows = false;
    bool m_is_done = false;
    bool m_wants_quit = false;
    Uint64 m_frames_since = 0;
    int m_frames = 0, m_frame_rate = 0;
};

enum class RaceEnd {
    LEFT,  // back to the launcher
    QUIT,
    NO_WINDOW,
    LOST,  // the graphics card stopped working
};

// Shows it until the player leaves.
RaceEnd runRace(Drawing& drawing, RaceDriver& driver, Settings& settings, const std::string& settings_path, const RaceChoices& choices, SDL_Window* near);
