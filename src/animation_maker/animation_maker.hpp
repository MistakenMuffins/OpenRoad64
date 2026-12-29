// The Animation Maker: a rider on a bike or somebody on foot, for whom one makes a movement. One turns the parts of the body
// with rings, as in Blender, at moments of a timeline; between them it goes on smoothly. It is saved in a mod, as
// assets/animation_file.hpp tells, and can be based on an animation of the game.
#pragma once

#include <SDL3/SDL.h>

#include <array>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "animation/made_animation.hpp"
#include "animation/rider_animation.hpp"
#include "menu/menu_input.hpp"
#include "movements/movement_edit.hpp"
#include "posed_body.hpp"
#include "race_screen/editor_floor.hpp"
#include "race_screen/race_pictures.hpp"
#include "race_screen/race_screen.hpp"
#include "race_screen/race_window.hpp"
#include "world_editor/editor_camera.hpp"
#include "world_editor/editor_controls.hpp"

class AnimationMaker {
public:
    enum class Tab { BONES, OPEN, START_FROM };  // as TAB_BONES and so on
    static constexpr int TAB_COUNT = 3;
    enum class Axis { FREE, X, Y, Z };
    // What the panel and the timeline have. The rows of the list follow behind LIST_ROW.
    enum ControlId : int {
        TAB_BONES, TAB_OPEN, TAB_START_FROM,
        TURN_X, TURN_Y, TURN_Z, MOVE_X, MOVE_Y, MOVE_Z,
        TURN, MOVE, AXIS, RESET, FREE_BONE, MIRROR, UNDO, REDO,
        FIGURE, BODY, BIKE, RIDE, SECONDS, END, USE, NAME, MOD, NEW, COPY_LINES, SAVE, BACK,
        PLAY, LAST_KEY, NEXT_KEY, ADD_KEY, COPY_KEY, PASTE_KEY, DELETE_KEY, SPEED,
        LIST_ROW
    };
    using Control = EditorControl;

    // The drawing and the settings have to stay. `mods`: the folder with all of them.
    AnimationMaker(Drawing& drawing, const Settings& settings, const std::filesystem::path& mods, SDL_Window* window);
    ~AnimationMaker();
    AnimationMaker(const AnimationMaker&) = delete;
    AnimationMaker& operator=(const AnimationMaker&) = delete;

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
    const MovementDocument& document() const { return m_document; }
    std::vector<Control> controls() const;
    std::size_t bone() const { return m_bone; }
    float time() const { return m_time; }
    bool isPlaying() const { return m_is_playing; }
    bool isBusy() const { return m_operation.has_value(); }
    const std::string& message() const { return m_message; }
    const PosedBody& body() const { return m_body; }
    Vec3f jointOf(std::size_t bone) const;  // where it is now
    SDL_FPoint placeOnRing(Axis axis, float degrees) const;  // of the selected bone, in layout units
    SDL_FPoint placeOnTimeline(float seconds) const;

private:
    struct BikeKind {
        TextId model;
        std::string name;
        BikeParams params;
        bool is_cruiser = false;
    };
    // What the mouse can take hold of around the selected bone's joint.
    struct Handle {
        bool moves = false;
        Axis axis = Axis::X;
        bool operator==(const Handle&) const = default;
    };
    // Something that follows the mouse or the stick until it is confirmed.
    struct Operation {
        bool moves = false;
        Axis axis = Axis::FREE;
        bool is_dragged = false;  // with the button down
        AnimationFile before;
        Vec3f first;              // degrees or metres
        Vec3f joint;
        Quat frame;               // the axes that it is turned around, in the world
        std::optional<SDL_FPoint> last;  // where the mouse was
        float amount = 0;         // around or along the axis: radians or metres
        Vec3f way;                // of a free movement, in the world
        std::string typed;
    };

    // animation_maker.cpp
    FigureKind figure() const { return m_document.animation().figure; }
    bool isRider() const { return figure() != FigureKind::FOOT; }
    const Joints& joints() const { return m_drawing.assets.joints[static_cast<std::size_t>(figure())]; }
    const BikeKind* bike() const;  // null on foot
    RiderFigure riderFigure() const;
    const Model& model() const;
    TextId modelId() const;
    void chooseBike(int direction);

    void show();  // works out what is seen now
    void pose(float seconds);
    const MadeAnimation& made();
    void goTo(float seconds);  // stops there
    void play(bool on);

    Quat axesOf(std::size_t bone, bool moves) const;
    Vec3f axisInWorld(const Operation& operation) const;
    std::optional<Handle> handleAt(SDL_FPoint mouse) const;
    float metresOf(float units, const Vec3f& place) const { return units * m_camera.metresEachUnit(place); }
    void begin(bool moves, Axis axis);
    void follow(SDL_FPoint mouse);
    void turnBy(float across, float up);  // with the stick, in seconds of the whole way
    void applyOperation();
    void finish(bool keeps);
    Vec3f turnNow(std::size_t bone) const;  // in degrees: also of one that has no key yet
    Vec3f moveNow() const;
    void step(bool moves, float Vec3f::*axis, int direction);
    void change(AnimationFile animation, bool has_worked = true);
    void resetBone();

    bool mayLose(int id);  // asks once, if something isn't saved
    void save();
    void leave(bool may_lose);
    void rename(bool on);
    void copyLines();

    void handleKey(const SDL_KeyboardEvent& key);
    bool handleOperationKey(const SDL_KeyboardEvent& key);
    void handleMouse(const SDL_Event& event);
    void pressAt(SDL_FPoint mouse);
    void dragTimeline(SDL_FPoint mouse);
    void dropKey();  // where it has been dragged to
    void typeWithGamepad(int button);
    void handleGamepad(const SDL_Event& event);

    void buildScene();
    void addHandles(LineDrawer& lines) const;

    // maker_panel.cpp
    void press(int id, int direction);
    void pressRow(std::size_t number);
    void activateFocus();
    void moveFocus(int across, int down);
    void scroll(int rows);
    std::vector<TextId> animationsToStartFrom() const;
    std::vector<std::string> listNames() const;
    std::optional<std::size_t> listChoice() const;
    void addTimeline(std::vector<Control>& to) const;
    SDL_FRect track() const;  // of the timeline, from its beginning to its end
    float secondsAt(SDL_FPoint mouse) const;
    std::optional<std::size_t> keyUnder(SDL_FPoint mouse) const;
    void drawPanel(OverlayPainter& painter) const;
    void drawTimeline(OverlayPainter& painter) const;
    void drawHelp(OverlayPainter& painter) const;

    Drawing& m_drawing;
    const Settings& m_settings;
    LetterPictures m_letters;
    RacePictures m_pictures;
    RaceWindow m_window;
    EditorFloor m_floor;
    MenuInput m_input;
    MovementDocument m_document;
    EditorCamera m_camera;
    Scene m_scene;

    std::vector<BikeKind> m_bikes;
    std::array<std::size_t, 2> m_bike{};                  // in m_bikes, by FigureKind
    std::array<int, FIGURE_KIND_COUNT> m_body_number{};  // who it is

    std::optional<MadeAnimation> m_made;
    std::uint32_t m_made_of = 0, m_baked_of = 0;  // the document's revisions
    std::vector<GestureAnimations> m_gesture;     // the same, as a race plays it
    AnimationSet m_animations;
    RiderPose m_pose;
    WheelPoses m_wheels;
    PosedBody m_body;
    Vec3f m_seat;  // where the body is
    Quat m_lean;

    Tab m_tab = Tab::BONES;
    std::size_t m_bone = 1;
    std::size_t m_scroll = 0;
    float m_time = 0;  // on the timeline
    bool m_is_playing = false;
    float m_play_time = 0;  // since it began, however often it has begun again
    int m_speed = 0;        // in SPEEDS
    bool m_rides = false;
    float m_passed = 0;     // metres
    double m_seconds = 0;

    Axis m_axis = Axis::FREE;
    std::optional<Operation> m_operation;
    std::optional<Handle> m_handle;               // that the mouse is on
    std::optional<std::size_t> m_pointed_bone;
    std::optional<AnimationFile::Key> m_copied_key;
    bool m_scrubs = false;
    std::optional<float> m_dragged_key;           // where it was before
    AnimationFile m_before_drag;

    SDL_FPoint m_pointer = {};
    int m_focus = TAB_BONES;
    enum class Drag { NONE, ORBIT, PAN } m_drag = Drag::NONE;
    SDL_FPoint m_left_stick = {}, m_right_stick = {};
    float m_right_trigger = 0, m_left_trigger = 0;
    bool m_uses_gamepad = false;
    std::optional<std::string> m_typed_name;

    std::string m_message;
    std::optional<int> m_asked;  // the control that has to be pressed once more
    Uint64 m_last_ns = 0;
    bool m_is_done = false;
    bool m_wants_quit = false;
};

// Shows it in the program's window until the player leaves.
RaceEnd runAnimationMaker(Drawing& drawing, const Settings& settings, const std::filesystem::path& mods, SDL_Window* window);
