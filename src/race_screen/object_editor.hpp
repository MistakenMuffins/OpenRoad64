// The Object Editor: a bike on a dark floor, drawn as in a race, that one turns with the mouse. It has cars, street lamps and
// whatever else stands beside the roads too. "Place this light" puts a shining light on the mouse, and a click
// fixes it to the thing, on its surface or inside it. "Window" marks windows, on buildings too. All is saved at once in the thing's file in objects.
// It is a tool for making mods, and for testing the lights.
#pragma once

#include <SDL3/SDL.h>

#include <array>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "assets/buildings.hpp"
#include "assets/model_places.hpp"
#include "menu/menu_input.hpp"
#include "race_pictures.hpp"
#include "race_screen.hpp"
#include "race_window.hpp"

class ObjectEditor {
public:
    enum Button : int { BUTTON_GROUP, BUTTON_OBJECT, BUTTON_KIND, BUTTON_PLACE, BUTTON_WINDOW, BUTTON_SIZE, BUTTON_HALO, BUTTON_COLOR, BUTTON_TURN, BUTTON_PAIRS, BUTTON_INSIDE, BUTTON_CLEAR, BUTTON_IGNORE, BUTTON_DARK, BUTTON_BACK, BUTTON_COUNT };

    // All have to stay. The lamps are changed in the drawing's assets too, so that the next race has them.
    ObjectEditor(Drawing& drawing, const Settings& settings, std::string object_folder, SDL_Window* window);
    ~ObjectEditor();
    ObjectEditor(const ObjectEditor&) = delete;
    ObjectEditor& operator=(const ObjectEditor&) = delete;

    void handleEvent(const SDL_Event& event);
    DrawResult draw(Uint64 now_ns);  // SDL_GetTicksNS()'s time

    bool hasWindow() const { return m_window.isOpen(); }
    bool isDone() const { return m_is_done; }
    bool wantsQuit() const { return m_wants_quit; }

    // For the test.
    Frame frame(int width = 0, int height = 0);
    static SDL_FRect buttonRect(int button);
    const RaceWindow& window() const { return m_window; }
    const TextId& object() const { return shown().id; }
    LightKind kind() const { return m_kind; }
    LightColor nextColor() const { return m_color; }
    std::span<const ObjectLight> lamps() const;
    std::optional<SDL_FPoint> onScreen(const Vec3f& place) const;  // of a place on the thing, in layout units
    static constexpr int GROUP_COUNT = 5;  // bikes, vehicles, street lamps, other things, buildings
    int group() const { return m_group; }
    float heading() const { return m_heading; }
    std::size_t windowCount() const;  // on the thing's pictures

private:
    static constexpr int BIKES = 0, VEHICLES = 1, STREET_LAMPS = 2, OTHERS = 3, BUILDINGS = 4;
    struct EditedObject {
        TextId id;
        std::string name;
        const Model* model;
        ModelId uploaded;
    };
    // A pixel of one of the thing's pictures.
    struct PicturePlace {
        TextId texture;
        int x = 0, y = 0;
    };

    std::vector<EditedObject>& all() { return m_objects[static_cast<std::size_t>(m_group)]; }
    const EditedObject& shown() const { return m_objects[static_cast<std::size_t>(m_group)][m_object]; }
    float size() const;  // 1: as large as a bike
    Vec3f standsAt() const;  // where the model's middle is: its wheels are on the floor
    void chooseGroup(int direction);
    void chooseObject(int direction);
    void nowShown();
    void press(int button, int direction = 1);
    void clear();  // all lights and windows, or if there are none it puts on the usual lights
    void switchIgnoresLight();
    bool isBuilding() const { return m_group == BUILDINGS; }
    void addBuildings();
    void beginPlacing(LightKind kind);
    void beginMarking();
    void stopPlacing();  // a light that was picked up goes back
    bool isBusy() const { return m_placing.has_value() || m_marks; }
    void place();
    void placeLamp();
    void pickUpAt(SDL_FPoint mouse);
    void takeOffAt(SDL_FPoint mouse);
    std::optional<std::size_t> lampAt(SDL_FPoint mouse) const;
    void setLamps(std::vector<ObjectLight> lamps);
    void changeSize(int direction);
    void changeHalo(int direction);
    void changeAll(float ObjectLight::* value, float to);  // of the lights that are on the thing
    void changeKind(int direction);
    void changeColor(int direction);
    void changeTurn(int direction);
    std::vector<ObjectLight> ownLamps() const;  // that nobody has placed
    float Vec3f::*sideways() const;
    float front() const;  // which way the thing's front is, in degrees
    std::optional<ObjectLight> twinOf(const ObjectLight& light) const;  // on the other side of the thing
    float usualDepth(const std::vector<ModelHit>& hits) const;          // where a light goes along the ray, in metres
    std::optional<PicturePlace> pictureAt(SDL_FPoint mouse) const;
    std::optional<std::pair<TextId, TextureWindow>> windowAtPointer() const;  // between the first corner and the mouse
    void markCorner();
    void changeWindows(const TextId& texture, TextureWindows windows);
    std::vector<TextId> pictures() const;
    bool ignoresLight() const { return m_drawing.assets.ignore_light.contains(shown().id); }
    void save();
    void act(MenuAction action);
    void handleMouse(const SDL_Event& event);
    void turnWheel(const SDL_MouseWheelEvent& wheel);
    static std::optional<int> buttonAt(SDL_FPoint mouse);
    void noteHeld(const SDL_Event& event);
    void moveOn(float seconds);
    void turn(float across, float up);
    void zoom(float steps);  // above 0: nearer, to what the mouse is on
    Vec3f eyeFromObject() const;
    Camera camera() const;
    float middleHeight() const;  // of what the camera looks at, above the floor
    float viewLeft() const;  // the part of the picture's width that the buttons take
    float zoomAcross() const;
    // From the eye through a point of the picture, in the thing's own metres.
    Vec3f rayThrough(SDL_FPoint point) const;
    std::vector<ObjectLight> lampsAtPointer() const;  // two of them with their twins
    void buildFloor();
    void buildScene();
    std::string labelOf(int button) const;
    void drawPanel(OverlayPainter& painter);

    Drawing& m_drawing;
    const Settings& m_settings;
    const std::string m_folder;
    LetterPictures m_letters;
    RacePictures m_pictures;
    RaceWindow m_window;
    MenuInput m_input;
    std::array<std::vector<EditedObject>, GROUP_COUNT> m_objects;
    int m_group = BIKES;
    std::size_t m_object = 0;
    TextureId m_floor_picture;
    ModelId m_floor;
    Scene m_scene;

    float m_heading = 0.6f, m_pitch = 0.25f, m_distance = 3.6f;  // of the camera around the thing, in radians and metres; for larger things more
    Vec3f m_looked_at = {};  // from the middle of the thing
    bool m_spins = true;                                         // by itself, until somebody turns it
    bool m_is_dark = true;
    std::optional<LightKind> m_placing;
    std::optional<std::vector<ObjectLight>> m_before_pick;  // all lights, before one of them was picked up
    LightKind m_kind = LightKind::HEAD;  // of the next light
    float m_glow = 1;           // of the light in the hand, or of the next one
    float m_halo = 1;           // the same
    float m_turn = 0;           // the same: which way it shines, in degrees to the left of the model's x axis
    LightColor m_color;         // the same
    bool m_in_pairs = false;
    bool m_is_inside = false;   // the light goes into the middle of what the mouse is on
    float m_depth = 0;          // so much further along the ray, in metres
    float m_depth_keys = 0;     // -1 to 1
    bool m_marks = false;       // windows
    std::optional<PicturePlace> m_corner;  // the window's first one
    std::vector<Building> m_buildings;
    SDL_FPoint m_pointer = {};
    bool m_has_pointer = false;  // it is over the thing's side of the picture
    std::optional<SDL_FPoint> m_pressed_at;  // the left button is down since there
    bool m_is_dragging = false;
    std::array<bool, 4> m_held{};  // left, right, up, down
    float m_zoom_keys = 0, m_zoom_triggers = 0;  // -1 to 1
    SDL_FPoint m_left_stick = {}, m_right_stick = {};
    int m_button = BUTTON_GROUP;
    std::string m_message;
    Uint64 m_last_ns = 0;
    bool m_is_done = false;
    bool m_wants_quit = false;
};

// Shows it in the program's window until the player leaves.
RaceEnd runObjectEditor(Drawing& drawing, const Settings& settings, const std::string& object_folder, SDL_Window* window);
