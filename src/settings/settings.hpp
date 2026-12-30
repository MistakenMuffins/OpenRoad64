#pragma once
#include <array>
#include <string>

#include "audio/speakers.hpp"
#include "controls.hpp"
#include "game/original_bugs.hpp"
#include "mod_settings.hpp"

constexpr int VOLUME_MAX = 10;
constexpr int SAVE_SLOTS_MAX = 10;

// Whose pictures are shown, wherever there are new ones: art/new_graphics.json lists them. What has none stays the original's.
enum class GraphicsStyle { ORIGINAL, NEW };
constexpr int GRAPHICS_STYLE_COUNT = 2;

// The shape of the race's picture. What is left of the window stays black. A wider one shows more at the sides.
enum AspectRatio : int { ASPECT_ORIGINAL, ASPECT_WINDOW, ASPECT_16_9, ASPECT_21_9, ASPECT_32_9, ASPECT_COUNT };  // the numbers are in settings files

// Which songs play in turn: the game's with those of mods, the player's own in the folder music/, or all of them.
enum class SongChoice { GAME, BOTH, OWN };
constexpr int SONG_CHOICE_COUNT = 3;

// What the player chose, kept in a small text file of `name=value` lines.
struct Settings {
    std::string rom_path;  // UTF-8

    // Gameplay
    std::string language = "en";  // the name of a file in lang/
    bool open_launcher = true;  // false: straight into the game
    bool background_input = false;
    int save_slots = SAVE_SLOTS_MAX;
    bool skip_intro = false;
    bool check_updates = true;     // asks GitHub at the start whether there is a newer version; see updates/updates.hpp
    bool discord_presence = true;  // friends there see what is played; see discord/discord.hpp
    int hud = 0;  // 0 like the N64's, 1 plain; the HUD's scripts ask for it

    // Graphics
    int graphics_style = 0;  // a GraphicsStyle
    bool has_new_clouds = false;  // our own, by the weather's amount: "sky" in art/new_graphics.json
    bool sky_turns = false;       // more slowly than the world, as on the N64, and with the wind; false: the clouds keep their places
    int window_width = 1280;
    int window_height = 720;
    bool fullscreen = false;
    int internal_resolution = 0;  // times the N64's own; 0 follows the window
    int anti_aliasing = 4;        // samples; 0 is off
    int aspect_ratio = ASPECT_ORIGINAL;
    int texture_filter = 0;       // 0 as on the N64, 1 smooth, 2 sharp pixels
    bool vsync = true;
    bool show_frame_rate = false;
    int draw_distance = 0;        // 0 as on the N64, 1 further, 2 no limit
    int detail_distance = 0;      // 0 as on the N64, then further
    bool always_show_cars = false;  // also those that aren't on the road yet, or not any more: race_view/standing_vehicles.hpp
    bool has_sunlight = true;     // false: as on the N64, the same light from everywhere
    bool has_shadows = true;      // of everything, made of blocks; false: only the original's, flat ones of bikes and riders
    bool has_halos = true;        // around lamps and windows far away, and the blinkers of the police
    // These two have no row in the menu yet: its Graphics tab is full.
    bool smooth_distance = true;  // smaller pictures of textures for far away, so they don't shimmer
    int anisotropy = 16;          // keeps those sharp on the road; 1 is off

    Controls controls;

    // Who plays at this PC, as chosen last. While the program runs that is in the RaceChoices.
    int player_count = 1;
    std::array<int, MAX_SCREEN_PLAYERS> devices = {};  // a RideDevice for each

    // The original's bugs, each with its own switch. Those of a race only count for who hosts it.
    OriginalBugs bugs = OriginalBugs::defaults();

    // Audio
    int volume = VOLUME_MAX;  // 0 is silent
    int music_volume_race = 7;   // the original's two, which start like this
    int music_volume_menu = VOLUME_MAX;
    int songs = static_cast<int>(SongChoice::BOTH);
    std::string speakers;     // the device's name; empty is the system's default
    int speaker_setup = 0;    // a SpeakerSetup
    bool background_sound = true;
    bool other_engines = true;  // the bikes of others are heard too; in the original only one's own
    bool vary_sounds = true;  // of several for the same thing never the same twice in a row, and each a little different

    // Online
    std::array<std::string, MAX_SCREEN_PLAYERS> player_names;  // which the others see
    std::string join_address = "127.0.0.1";
    int host_port = 7764;
    bool allow_mod_downloads = false;  // when hosting: who joins gets the mods that he lacks
    bool host_for_network = true;

    // For those who make mods. All of it is off at first, so that nobody comes upon it by accident. What is off here only has no
    // row or key: scripts can still open it.
    bool shows_world_editor = false;  // in the main menu, as the next two
    bool shows_object_editor = false;
    bool shows_animation_maker = false;
    bool has_debug_panel = false;  // F3 and its row in the pause menu
    bool has_lights_key = false;   // F4
    bool shows_viewer = true;     // on the first screen, in developer builds

    ModSettings mods;  // in a file of their own

    bool operator==(const Settings&) const = default;
};

// A missing file, or a missing line, gives the defaults.
Settings loadSettings(const std::string& file_path);
// Only writes what this program has changed since it read or wrote the file: another one that runs beside it may have
// changed other things.
bool saveSettings(const std::string& file_path, const Settings& settings);
