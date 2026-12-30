// Runs the mods' ui.lua: the pieces of the HUD, and the menus. Unlike a race's scripts (race_scripts.hpp) these run on each
// player's own PC, in a Lua state of their own. They can look at the race but never change it, so everybody may have
// others. docs/modding.md has all that they can do.
//
// What they draw comes back as a DrawList, and a menu's rows as UiRow. Everything here is for the main thread.
#pragma once

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "game/physics/ride.hpp"
#include "game/world.hpp"
#include "mods/draw_list.hpp"
#include "mods/mod.hpp"
#include "mods/ui_values.hpp"
#include "mods/world_draw_list.hpp"

// The part of a window that something is drawn for.
struct UiView {
    float width = 320;
    float pixel = 1;     // how many units one of the original's pixels takes: more than 1 in a small part of the window
    int players = 1;     // how many parts the window has
    int column = 0, row = 0;  // which of them this is
    double seconds = 0;  // for whatever moves or blinks; stands still while the race does
    RiderId rider;       // whose part it is; nobody if it is the whole window of several
};

// The player's choice in the settings: settings.hud() in a script.
enum class HudStyle { N64, PLAIN };
constexpr int HUD_STYLE_COUNT = 2;

// What a script gets for an enum's value, such as "Handling.QUICK", and back. For HudStyle, GameMode, RaceLevel, Handling.
template <typename Enum>
std::string scriptText(Enum value);
template <typename Enum>
std::optional<Enum> enumFromScript(const std::string& text);

enum class RowType { ACTION, CHOICE, SLIDER, TEXT, HEADING, INFO, SPACE };
constexpr int ROW_TYPE_COUNT = 7;

struct UiRow {
    RowType type = RowType::ACTION;
    std::string key;    // the same in every picture and language
    std::string label;
    std::string value;
    std::string right;  // at the right end
    std::string note;   // the same, but small and red
    std::string help;
    bool is_enabled = true;
    std::optional<DrawColor> color;
    float number = 0, least = 0, most = 1;  // of a SLIDER
    std::string text;                       // of a TEXT
    int max_length = 0;
    // Only a GAME menu looks at these:
    bool has_left = true, has_right = true;  // whether a CHOICE goes on to that side, and has its bracket there
    std::optional<float> size;               // how high its capital letters are
    float indent = 0, gap = 0;               // room before it, and above it
    // With `x` and `y` it stands there instead of below the others. With `width` too it is a button of that size, with its text in the
    // middle and its brackets at both ends.
    std::optional<float> x, y, width, height;
    bool has_brackets = false;               // of a button: also while it isn't selected
    // What the script does with it; empty if it does nothing. They stay usable as long as somebody has them.
    std::function<void()> use;
    std::function<void(int direction)> change;
    std::function<void(int direction)> up_down;  // of a CHOICE: up (-1) and down (1) do this instead of going to another row
    std::function<void(float number)> slide;
    std::function<void(const std::string& text)> type_text;
};

// PAGE fills the window, PANEL is a box in the middle, BOTTOM leaves the view free. GAME is a page of the main game: a
// picture behind it, a heading in the picture's box and rows with [ ].
enum class MenuLook { PAGE, PANEL, BOTTOM, GAME };
constexpr int MENU_LOOK_COUNT = 4;

struct UiMenu {
    MenuLook look = MenuLook::PANEL;
    std::string title;
    std::string status;  // a line below it
    std::string help;    // for rows without their own
    std::optional<float> width;       // in units
    std::optional<float> value_left;  // where the values begin
    std::optional<float> top;         // of a PANEL, instead of the middle
    // Only of a GAME menu; x counts from the left end of the original's screen, which is 320 wide and in the middle.
    std::string background;           // a picture's ID; empty: whatever is behind the menu stays visible
    std::optional<float> left;        // of the rows
    std::optional<float> bottom;      // rows that don't fit above it scroll
    std::optional<float> size;        // of the rows' letters
    std::optional<float> row_height;
    std::string confirm, back;        // what the buttons do, for the hints; empty: as usual
    bool has_confirm = true, has_back = true;  // whether there are hints for them at all
    float wait = 0;                   // so many seconds nothing in it can be used, against accidents
    bool has_hints = true;            // of a GAME menu: any hints at all
    std::optional<float> lasts;       // so many seconds; then the script goes on by itself, see UiScripts::end()
    bool has_wheel = false;           // it uses the wheel itself
    std::string first;                // the key of the row that is selected first; empty: the topmost
    bool has_letters = false;         // it takes what is typed, whichever row is selected
    bool has_start = false;           // Start on a gamepad does something else than A
    bool has_shoulders = false;       // its shoulder buttons, and Q and E, do something
    bool has_click = false;           // it wants the clicks beside all rows, and Enter where no row can be selected
};

class UiScripts {
public:
    virtual ~UiScripts() = default;

    // Only before load().
    virtual void addFunction(UiFunction function) = 0;
    virtual std::vector<std::string> functionNames() const = 0;  // of those, such as "setup.start"
    // What sound.play("notice") and music.* do; without it nothing is heard. `play_page`: false if there is no such sound.
    virtual void setSound(std::function<bool(const std::string& name)> play_page, std::function<std::string()> song, std::function<void()> next_song) = 0;
    // The sounds, effects and the song that the scripts want on this PC, with a race or without. The numbers go on when the mods
    // are loaded again. Whoever plays them takes them with takeCues(): then those that don't last are forgotten.
    virtual const Cues& cues() const = 0;
    virtual Cues takeCues() = 0;
    // Has to stay.
    virtual void setKnowledge(const DrawKnowledge* knowledge) = 0;
    // Forgets the ones before. A mod whose ui.lua is broken is left out: the log says why, and so does `problems`.
    virtual void load(const std::vector<Mod>& mods, std::vector<std::string>& problems) = 0;
    // The player has set some of the mods' options anew.
    virtual void changeOptions(const std::map<TextId, OptionValue>& values) = 0;
    // The race they look at, or null. It has to stay until the next call.
    virtual void setRace(const World* world, std::span<const RiderId> own_riders) = 0;
    // For events.onRaceStart, onRaceEnd and onRide, once for each. setRace() comes first.
    virtual void raceStarted() = 0;
    virtual void raceEnded() = 0;  // not if the player leaves before
    virtual void sendRideEvents(std::span<const RideEvent> events) = 0;

    // --- HUD ---
    // Everything for one view, or for the window as a whole. A piece that fails isn't in it.
    virtual DrawList drawHud(const UiView& view, bool is_whole_window) = 0;
    virtual std::vector<std::string> hudNames() const = 0;

    // --- In the world ---
    virtual bool hasWorldDrawings() const = 0;
    // What all functions of world.addDrawing draw for one view. `eye` is its camera, which they may put elsewhere for this picture.
    virtual WorldDrawList drawWorld(const UiView& view, WorldEye& eye, const PicturePlaces& places) = 0;
    // Those of particles.add since the last time.
    virtual std::vector<NewParticle> takeParticles() = 0;

    // --- Menus ---
    struct OpenMenu {
        std::string id;
        int number = 0;       // another one each time that one opens
        std::string select;   // a row that a script wants to have selected; empty: none
        std::string selected;  // the key of the one that is; told by whoever shows it
    };
    // The last one is shown. Whoever shows it takes `select` and tells `selected`.
    virtual std::vector<OpenMenu>& openMenus() = 0;
    virtual void open(const std::string& id) = 0;
    virtual void closeMenus() = 0;
    virtual bool hasMenu(const std::string& id) const = 0;
    // Nothing if the script fails.
    virtual std::optional<UiMenu> menu(const std::string& id) = 0;
    virtual std::optional<std::vector<UiRow>> rows(const std::string& id) = 0;
    virtual DrawList drawMenu(const std::string& id, const UiView& view) = 0;
    // The player goes back. Without a function of its own, or if that fails, the menu closes.
    virtual void goBack(const std::string& id) = 0;
    virtual void end(const std::string& id) = 0;  // its time is over
    virtual void turnWheel(const std::string& id, int direction) = 0;
    virtual void click(const std::string& id, float x, float y) = 0;
    virtual void typeLetters(const std::string& id, const std::string& letters) = 0;
    virtual void eraseLetter(const std::string& id) = 0;
    virtual void pressStart(const std::string& id) = 0;
    virtual void pressShoulder(const std::string& id, int direction) = 0;

    // What a script wants to tell the player, or that one has failed at what he did. Empty if there is nothing new.
    virtual std::string takeMessage() = 0;
};

std::unique_ptr<UiScripts> makeUiScripts();
