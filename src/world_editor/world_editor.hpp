// The World Editor: the whole world as a race shows it, through which one flies or moves as in Blender. One puts props into it
// and draws roads, which are saved in the world.json of a mod, and looks at where the races go. What is the original's own
// can be looked at and copied, but never changed.
#pragma once

#include <SDL3/SDL.h>

#include <array>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "editor_camera.hpp"
#include "editor_controls.hpp"
#include "glow_outline.hpp"
#include "menu/menu_input.hpp"
#include "race_lines.hpp"
#include "race_screen/race_pictures.hpp"
#include "race_screen/race_screen.hpp"
#include "race_screen/race_window.hpp"
#include "race_view/object_lights.hpp"
#include "race_view/running_lights.hpp"
#include "worlds/road_mouth.hpp"
#include "worlds/world_edit.hpp"

class WorldEditor {
public:
    enum class Tab { PROPS, LIGHTS, ROADS, ZONES, RACES };  // as TAB_PROPS and so on
    static constexpr int TAB_COUNT = 5;
    enum class Tool { MOVE, TURN, SCALE };
    enum class Axis { FREE, X, Y, Z };
    // What the panel has. The rows of the list follow behind LIST_ROW.
    enum ControlId : int {
        TAB_PROPS, TAB_LIGHTS, TAB_ROADS, TAB_ZONES, TAB_RACES, TIME,
        SEARCH, GROUP, OTHER_PAGE, NEW_ROAD, ADD_POINTS,
        ROAD_WIDTH, ROAD_LOOK, ROAD_COLOR, ROAD_LINE_COLOR, ROAD_MIDDLE, ROAD_EDGES, ROAD_LOOP, ROAD_RACE, INSERT_POINT,
        ROAD_LAMPS, LAMP_SIDES, LAMP_MODEL,
        HOOK_ENDS, SNAP, ROAD_STRAIGHT,
        NEW_ZONE, ZONE_NAME, ZONE_RADIUS, ZONE_HEIGHT,
        SHOW_TRAFFIC, SHOW_PEOPLE, SHOW_POLICE, SHOW_PICKUPS, GO_TO_START, NEW_RACE,
        // The window of one's own race.
        RACE_NAME, RACE_ADD_POINTS, RACE_INSERT, RACE_CIRCUIT, RACE_BIG_GAME, RACE_LEVEL, RACE_BIKE_LEVEL, RACE_RIDERS, RACE_SKILL, RACE_AGGRESSION,
        RACE_POLICE, RACE_PEOPLE, RACE_VEHICLES, RACE_WEATHER, RACE_TIME, RACE_UNDO, RACE_REDO, RACE_DELETE, RACE_GO_TO_START, RACE_CLOSE,
        MOVE, TURN, SCALE, AXIS, COPY, DELETE_IT, UNDO, REDO, FRAME, ALL, NONE,
        WORLD, SAVE, BACK,
        LIST_ROW
    };
    using Control = EditorControl;

    // The drawing and the settings have to stay. `mods`: the folder with all of them.
    WorldEditor(Drawing& drawing, const Settings& settings, const std::filesystem::path& mods, SDL_Window* window);
    ~WorldEditor();
    WorldEditor(const WorldEditor&) = delete;
    WorldEditor& operator=(const WorldEditor&) = delete;

    void handleEvent(const SDL_Event& event);
    DrawResult draw(Uint64 now_ns);  // SDL_GetTicksNS()'s time

    bool hasWindow() const { return m_window.isOpen(); }
    bool isDone() const { return m_is_done; }
    bool wantsQuit() const { return m_wants_quit; }

    // For the test.
    Frame frame(int width = 0, int height = 0);
    void moveOn(float seconds);
    const RaceWindow& window() const { return m_window; }
    EditorCamera& camera() { return m_camera; }
    const WorldDocument& document() const { return m_document; }
    const EditSelection& selection() const { return m_selection; }
    std::vector<Control> controls() const;
    const SceneryItem* original() const { return m_original ? &*m_original : nullptr; }  // or another mod's
    bool isFlying() const { return m_is_flying; }
    float hour() const { return m_hour; }
    const RaceLines* lines() const { return m_lines ? &*m_lines : nullptr; }
    const RaceRoute& route() const { return m_route; }  // of the chosen race of one's own
    const std::string& message() const { return m_message; }
    bool showsHook() const { return m_hook.has_value(); }  // an end would be hooked where the mouse is

private:
    // A kind of thing that can be placed.
    struct PropKind {
        TextId model;
        std::string name;
        int group = 0;  // an ObjectGroup, or GROUP_OF_MODS
        bool is_lamp = false;  // then it is on the lamps' page, and only there
    };
    static constexpr int GROUP_OF_MODS = 6;  // behind those of ObjectGroup
    struct RaceEntry {
        TextId id;
        std::string name;
    };
    // What the mouse is on.
    struct Pointed {
        std::optional<std::size_t> prop = std::nullopt;
        std::optional<std::size_t> road = std::nullopt, point = std::nullopt;
        std::optional<std::size_t> zone = std::nullopt;
        std::optional<std::size_t> race_point = std::nullopt;  // of the chosen race
        std::optional<SceneryItem> original = std::nullopt;  // or of another mod
        std::string owner = {};                              // that mod; also if it is a road of its
        std::optional<Vec3f> place = std::nullopt;  // on the ground, on a road or on the thing
    };
    // How something is dragged over the ground.
    struct Grip {
        SDL_FPoint to_foot;  // on the screen, from the mouse to where the thing stands
        Vec3f from;          // the ground that is seen there at first
    };
    // Something that follows the mouse until it is confirmed.
    struct Operation {
        Tool tool = Tool::MOVE;
        WorldFile before;
        Vec3f middle;
        std::optional<SDL_FPoint> from;  // where the mouse was at first
        Axis axis = Axis::FREE;
        std::string typed;
        std::optional<Grip> grip = std::nullopt;  // it is dragged
    };
    // The left button, or the gamepad's A, is down in the world.
    struct Press {
        SDL_FPoint at;
        Pointed on;
        bool adds = false;
        bool is_done = false;   // there is nothing left to do for a click
        bool is_frame = false;  // it draws a frame around what is to be selected
        float seconds = 0;
    };
    struct StandingLights {
        RunningLights lights;
        LitThing thing;
    };

    // A place on a road's edge where an end of the chosen road can be hooked.
    struct HookSpot {
        MouthPlan plan;
        std::string road;  // as in RoadHook

        void hook(WorldRoad& of, bool is_start, float straight) const;
    };

    // world_editor.cpp
    void openMods();  // reads them again: the other mods' things are shown too
    void loadLists();
    std::string ownerOf(const SceneryItem& item) const;  // "": the original
    void updateWorld();   // puts the document's roads into the drawing
    void updateArea();
    void updateLines();
    std::optional<float> groundHeight(float x, float y, float z) const;
    std::optional<Vec3f> groundUnder(SDL_FPoint mouse, std::optional<std::size_t> without_road = std::nullopt) const;
    Pointed pointedAt(SDL_FPoint mouse) const;
    bool isLocked();
    void changeSelected(WorldFile world);
    void select(const Pointed& pointed, bool adds);
    void selectAll(bool all);
    void selectInFrame();
    bool isSelected(const Pointed& pointed) const;
    void frameSelected();
    void begin(Tool tool);
    void applyOperation();
    void finish(bool keeps);
    void copy();
    void deleteThem();
    void undo(bool again);
    void takeProp(const TextId& model);
    void placeProp();
    bool addAtPointer(WorldProp prop);
    std::optional<WorldProp> likeOriginal() const;  // one's own that is like the selected one of the original
    std::optional<WorldProp> oneMore() const;       // what Shift and a click on the ground place: another one like the selected
    void newRoad();
    void addPoint();
    void insertPoint();
    void changeRoad(const std::function<void(WorldRoad&)>& change);
    void newZone();
    void placeZone();
    void typeName(bool on);  // of the selected zone or race
    void changeZone(const std::function<void(WorldZone&)>& change);
    void save();
    void goBack();  // one step: stops what is going on, closes the race's window, or leaves
    void leave(bool may_lose);  // unsaved changes: only after a warning, and only with the button. Esc is pressed too easily
    void setFlying(bool flies);
    void stopInHand();
    bool isBusy() const { return m_operation || m_in_hand || m_draws_road || m_draws_race || m_new_zone || (m_press && m_press->is_frame); }
    bool isAdding() const { return m_holds_shift || m_holds_shoulder; }

    void handleKey(const SDL_KeyboardEvent& key);
    bool handleOperationKey(const SDL_KeyboardEvent& key);
    void handleMouse(const SDL_Event& event);
    void pressWorld();
    void dragOn();  // the pointer has moved with the button down
    void beginDrag();
    void releaseWorld();
    void handleGamepad(const SDL_Event& event);
    void movePointer(SDL_FPoint to);

    void buildScene();
    void addLightsNow(const RunningLights& lights, const LitThing& thing);
    void addOwnProps();
    void addLines(OverlayPainter& painter) const;
    void addHandles(OverlayPainter& painter) const;
    void addZones(OverlayPainter& painter) const;
    void drawCurves(LineDrawer& lines, std::span<const Bezier2> curves, float height, float width, const DrawColor& color) const;  // `height`: about that of the first one
    void addEmitters();
    void addPickups();
    float sunHeight() const;

    // road_hooks.cpp
    std::vector<LaidRoad> ownLaidRoads() const;
    std::optional<HookSpot> hookNear(const Vec3f& place, std::optional<float> reach = std::nullopt) const;
    bool snapsToRoads() const;
    void updateHookMark();
    std::optional<std::size_t> movedEnd() const;
    void snapMovedEnd(WorldFile& world) const;
    bool addHookedPoint();
    void turnHook(WorldRoad& road) const;
    void hookEnds();
    void addHookMark(LineDrawer& lines) const;

    // race_panel.cpp
    void newRace();
    void addRacePoint();
    void insertRacePoint();
    void changeRace(const std::function<void(WorldRace&)>& change);
    void closeRace();
    void updateRoute();
    void goToStart();
    float layoutWidth() const;
    bool isRaceOpen() const { return m_tab == Tab::RACES && m_selection.race; }
    void addRaceControls(std::vector<Control>& to) const;
    void pressRace(int id, int direction);
    std::string routeText() const;  // how long it is, or what is wrong
    void addRacePoints(OverlayPainter& painter) const;
    void drawRaceWindow(OverlayPainter& painter);

    // editor_panel.cpp
    void press(int id, int direction);
    void slide(int id, float value);
    void pressRow(std::size_t number);
    void activateFocus();
    void moveFocus(int across, int down);
    void scroll(int rows);
    std::vector<std::string> listNames() const;
    std::optional<std::size_t> listChoice() const;
    std::size_t rowsShown() const;
    float listTop() const;
    bool listsProps() const { return m_tab == Tab::PROPS || m_tab == Tab::LIGHTS; }
    std::vector<std::size_t> shownKinds() const { return kindsOn(m_tab); }
    std::vector<std::size_t> kindsOn(Tab tab) const;  // those that the search finds
    void addEditButtons(std::vector<Control>& to) const;
    void search(bool on);
    const PropKind* previewed() const;  // the prop in the list that the mouse is on, or the chosen one
    std::optional<View> previewOf(float width);
    void drawPanel(OverlayPainter& painter);
    void drawHelp(OverlayPainter& painter) const;
    std::string selectionText() const;

    Drawing& m_drawing;
    const Settings& m_settings;
    LetterPictures m_letters;
    RacePictures m_pictures;
    RaceWindow m_window;
    MenuInput m_input;
    GlowOutlines m_outlines;
    std::filesystem::path m_mods_folder;
    WorldDocument m_document;
    EditorCamera m_camera;

    std::vector<ModWorld> m_worlds;  // of all mods, as they are on the disk
    std::vector<PropKind> m_kinds;
    std::vector<RaceEntry> m_races;
    std::uint32_t m_races_of = 0;  // the world whose list this is

    // The world as it is drawn, but for the props.
    std::string m_roads_drawn;
    std::uint32_t m_revision = 0;
    Uint64 m_next_roads_ns = 0;
    std::uint32_t m_roads_number = 0;
    ShownArea m_area;
    bool m_is_built = false;
    std::vector<Instance> m_base;
    StandingParts m_moving_parts;
    PartClock m_part_clock;
    std::vector<StandingLights> m_lights;
    // What comes out of things. The mods' own effects are read with the mods.
    std::unique_ptr<ModModels> m_mod_effects;
    Effects m_effects = Effects(nullptr);
    ModelEmitters m_emitters;
    float m_emit_seconds = 0;  // since the last picture
    std::map<TextId, RunningLights> m_lights_of_props;  // by their models
    std::vector<SceneryItem> m_originals;
    Scene m_scene, m_preview;

    Tab m_tab = Tab::PROPS;
    std::string m_search;
    bool m_is_searching = false;
    int m_group = -1;  // -1: all
    std::size_t m_scroll = 0;
    std::optional<std::size_t> m_kind, m_race;  // chosen in the list
    float m_hour = 12;
    bool m_shows_traffic = true, m_shows_people = false, m_shows_police = false, m_shows_pickups = true;
    std::optional<RaceLines> m_lines;
    RaceRoute m_route;
    std::optional<JoinedRoads> m_joined;  // of the roads that are drawn now
    std::uint32_t m_joined_of = 0, m_route_of = 0;
    std::optional<std::size_t> m_route_race;

    EditSelection m_selection;
    std::optional<SceneryItem> m_original;  // selected to look at
    Pointed m_pointed;
    std::optional<Operation> m_operation;
    std::optional<WorldProp> m_in_hand;
    bool m_is_dragged = false;  // the thing in the hand, with the button down
    std::optional<Press> m_press;
    bool m_draws_road = false;
    bool m_snaps = true;             // the ends of roads to other roads
    std::optional<HookSpot> m_hook;  // where that would be now
    std::optional<WorldZone> m_new_zone;   // follows the mouse until it is placed
    bool m_draws_race = false;             // each click is one more point of the chosen race
    std::optional<std::string> m_typed_name;  // of the selected race, or of the selected zone, without the mod
    Axis m_axis = Axis::FREE;

    SDL_FPoint m_pointer = {};
    bool m_has_pointer = false;  // it is over the world
    int m_focus = TAB_PROPS;
    std::optional<int> m_slider;  // that the mouse holds
    enum class Drag { NONE, ORBIT, PAN } m_drag = Drag::NONE;
    bool m_is_flying = false;
    float m_speed = 40;  // metres a second
    std::array<bool, 7> m_held{};  // right, left, ahead, back, up, down, fast
    SDL_FPoint m_left_stick = {}, m_right_stick = {};
    float m_right_trigger = 0, m_left_trigger = 0;
    bool m_uses_gamepad = false;
    bool m_holds_shift = false;  // from its events: a fast click is over before the frame that asks for the key
    bool m_holds_shoulder = false;  // the left one: it is the gamepad's Shift
    bool m_shoulder_added = false;  // so letting go of it doesn't turn the page

    std::string m_message;
    bool m_may_leave = false;  // he was told that it isn't saved
    double m_seconds = 0;
    Uint64 m_last_ns = 0;
    bool m_is_done = false;
    bool m_wants_quit = false;
};

// Shows it in the program's window until the player leaves.
RaceEnd runWorldEditor(Drawing& drawing, const Settings& settings, const std::filesystem::path& mods, SDL_Window* window);
