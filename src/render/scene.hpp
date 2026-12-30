// What the game tells the renderer to draw, as plain data. The game fills a Scene each frame and
// chooses the cameras; everything else is the renderer's job. x is across, y ahead, z up; metres.
#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

#include "assets/model.hpp"
#include "core/slot_list.hpp"
#include "game/core/vec.hpp"

// Things that were given to the renderer once and are now only named. See renderer.hpp.
using TextureId = Id<struct RenderTexture>;
using TextureSetId = Id<struct RenderTextureSet>;
using ModelId = Id<struct RenderModel>;

// A place in the world. Double, so that things far from the origin don't shake.
struct Vec3d {
    double x = 0, y = 0, z = 0;
};

// Each from 0 to 1, as shown on the screen: like the N64, all mixing is done with these values.
struct Rgba {
    float red = 1, green = 1, blue = 1, alpha = 1;
};

// Where a bone is, from its parent, as in Bone.
struct BonePose {
    Vec3f position;
    Quat rotation;
};

// A model or mesh somewhere in the world. Its colour is texture * light + glow.
struct Instance {
    static constexpr int BY_DISTANCE = -1;
    static constexpr std::uint32_t AT_REST = UINT32_MAX;

    ModelId model;
    Vec3d position;
    Quat rotation;
    Vec3f scale = {1, 1, 1};  // above 0
    // On the N64 the colour of the ground below. Black with a see-through texture makes a shadow.
    // With an alpha below 1 all of it is see-through.
    Rgba light;
    Rgba glow = {0, 0, 0, 0};  // its alpha isn't used
    TextureSetId textures;     // for the parts that have none of their own, such as a rider's skin
    int level = BY_DISTANCE;   // or the number of a level of detail
    // Where its bones start in Scene::poses: all bones of the chosen level, or with BY_DISTANCE those
    // of all levels, one level after the other.
    std::uint32_t first_pose = AT_REST;
    // Above 0: lies on a surface, such as a shadow, and never flickers with it. Higher ones cover
    // lower ones.
    int decal_layer = 0;
    std::uint32_t hidden_pieces = 0;  // a bit for each of its model's loose pieces, see assets/model_pieces.hpp. Only in the best level of detail
    bool faces_eye = false;     // turns about z in each view until its x axis points to the camera: flat trees
    bool has_one_shade = false;  // all of it is in the shadow or in the sun: for what moves about
    bool has_near_fog = false;  // see Fog::near_far_limit
    bool textures_stand_still = false;  // animated ones show their first picture
    bool has_dark_blinkers = false;  // the lamps that blink on its textures are off: see withDarkFrame()
    bool ignores_light = false;  // always as bright as its texture: no sun, night, lamps or shade of the ground. Fog hides it still
};

// A flat picture on a surface, such as a skid mark: x of its rotation is across, y up in the
// picture, z away from the surface.
struct Decal {
    TextureId texture;
    Vec3d position;  // of its middle
    Quat rotation;
    float width = 1, height = 1;
    Rgba light;
    int layer = 1;
};

enum class PictureColors : std::uint8_t {
    TINTED,      // texture * color
    TWO_COLORS,  // from second_color where the texture is black to color where it is white
    SHAPE,       // only color; the texture is the shape. For letters
};

enum class SpriteUnit : std::uint8_t {
    METRES,
    SCREEN,  // one is a pixel of the N64's 240 rows, however far away it is
};

// A flat picture that faces the camera, unless it is to stand: smoke, sparks, signs over a rider.
struct Sprite {
    TextureId texture;
    Vec3d position;  // of its middle
    float width = 1, height = 1;
    SpriteUnit unit = SpriteUnit::METRES;
    float shrink = 0;  // for SCREEN: how much smaller with the N64's depth; the original uses 0.98
    float turn = 0;    // in radians, counterclockwise
    std::optional<Vec2f> stands_along = std::nullopt;  // for METRES: upright, with its width this way (length 1), whoever looks at it
    Rgba color;
    Rgba second_color;
    PictureColors colors = PictureColors::TINTED;
    bool mirror_x = false, mirror_y = false;
    bool hidden_by_nearer = true;  // false: seen through everything
    bool in_fog = false;           // the original's sprites aren't
    bool ignores_light = false;    // the night doesn't make it darker
    bool catches_light = false;    // for stands_along: fog, in which one sees the light of the lamps
};

// A flat triangle with colours at its corners, seen from both sides. It is mixed with what is behind it, the farthest first, so it is
// for beams, ribbons and the like: a solid thing is better a model.
struct Triangle {
    struct Corner {
        Vec3d position;
        float u = 0, v = 0;  // in the picture
        Rgba color;          // times the picture's
    };
    TextureId texture;  // none: only the colours
    std::array<Corner, 3> corners;
    bool in_fog = true;
};

// The original's fog: it depends on the depth value, so it comes slowly at first and is complete at
// the camera's far limit.
struct Fog {
    bool is_on = true;
    Rgba color = {123 / 255.0f, 140 / 255.0f, 206 / 255.0f, 1};
    float start = 0.996f, end = 1;  // depth: 0 at the camera's near limit, 1 at the far one
    // The original has more fog on bikes, riders and other models near the camera than on the ground
    // below them, as if the far limit were here. Only for instances with has_near_fog, and only while
    // the player sees no further than on the N64. 0: they get the same as all others.
    float near_far_limit = 327.67f;
    // The weather's, from 0 to 1: brings the fog nearer, down to some 80 m, however far the player's settings let him see.
    float thickness = 0;
};

// Clouds and mountains far away: pictures side by side in a ring around the camera. As in the original
// they move with the camera's heading and pitch, but don't lean with it. Sizes are in pixels of a view
// that is 240 high.
struct CloudLayer {
    TextureSetId strips;        // as many as the panorama has
    float from = 0, until = 0;  // the layer comes while SceneWeather::clouds goes from one to the other
    float drift = 0;            // how fast it goes with the wind; 1 is usual
};
struct Panorama {
    TextureSetId strips;  // none: no panorama. Going to the right they follow each other
    // The new clouds, from the farthest to the nearest. With some `strips` is only the sky behind them, and no other clouds are
    // drawn for the weather. At most MOST_CLOUD_LAYERS.
    std::vector<CloudLayer> clouds = {};
    float strip_width = 80, strip_height = 200;
    float top = -80;                  // when the camera looks straight ahead
    float rows_by_pitch = 200;        // how far it moves for looking up, times the sine of the angle
    float first_heading = 202.5f;     // where the first strip starts, in degrees from x to y
    // How many columns a view shows. 0: as many as keep the shape of the pictures. The original always
    // shows 320, so with two players side by side or on top of each other the sky is stretched.
    float columns = 0;
    // Each cloud stays over the same place on the horizon, however the camera turns, and no wind moves it. Else the ring goes round
    // more slowly than the world, as in the original.
    bool is_still = false;
};

// Behind everything.
struct Background {
    Rgba horizon = {123 / 255.0f, 140 / 255.0f, 206 / 255.0f, 1};
    Rgba above = horizon;
    Panorama panorama;
};

// The light of the sun, or at night the moon. Only seen with RenderSettings::has_sunlight or has_shadows, or in some weather. As
// it is here the ground looks as in the original, which has the same light from everywhere: `direct` and `around` make 1 on it.
struct Sunlight {
    Vec3f to_light = {-0.5f, -0.5f, 0.70710678f};  // length 1
    Rgba direct = {0.32f, 0.32f, 0.32f, 1};  // on flat ground. This is what a shadow takes away
    Rgba around = {0.68f, 0.68f, 0.68f, 1};  // from the sky, so also in the shadow
    Rgba flash = {0, 0, 0, 1};              // the part of `around` that is only a lightning's: no lamp goes out for that
    Rgba sky;                               // the background and the fog are multiplied with it
    Rgba disc = {1, 1, 0.85f, 1};
    float stars = 0;                        // how bright
    float lamps = 0;  // from 0 to 1: how bright lamps are at least at this time of day. The renderer doesn't need it
};

// What the weather adds to a scene. Its darker light and thicker fog are in `sunlight` and `fog`. All parts go from 0 to 1.
struct SceneWeather {
    bool is_on = false;
    float rain = 0, snow = 0;  // that falls
    Vec3f rain_speed, snow_speed;  // in metres a second
    Vec3f rain_moved, snow_moved;  // all the way since the beginning; a multiple of 32 m less is the same
    float clouds = 0;
    Rgba cloud_color;
    Vec2f clouds_moved;
    float wet = 0;    // shining roads
    float heat = 0;   // of the air over the ground: what is far away shimmers, and roads there mirror the sky
    float white = 0;  // snow on the ground
    float bolt = 0;   // how bright the lightning is in the sky, and where: in radians from x to y
    float bolt_heading = 0;
    std::uint32_t bolt_shape = 0;
};

// The light of a lamp on the ground: an oval on flat ground. It is cast from the lamp, so it bends with the road. Its brightness
// is only worked out at the corners of a coarse grid, as the N64 would do it, which gives it its look. The puddles are those of
// our Atmos mod.
struct LightPool {
    float ahead = 0;               // its middle, in metres from the lamp to where it shines
    float half_width = 1;
    float half_length = 1;
    float strength = 0;            // from 0 to 1; 0: none
    float height = 1;              // of the lamp over that flat ground, in metres
};

// A lamp. On the ground it makes its puddle, and it lights whatever else is in its cone. Its beam and its glow are seen in the
// air. With RenderSettings::has_shadows things throw shadows in its light, but never the one that it is on: whatever is around the
// lamp itself. A view shows the nearest MOST_LIGHTS of those that reach into it, and shadows of those that light the most near the camera.
struct Light {
    Vec3d position;
    Vec3f direction = {1, 0, 0};  // length 1
    Rgba color;                   // its alpha isn't used
    float brightness = 1;         // 1: as bright as day, close to it
    float reach = 30;             // metres
    float angle = 25;             // from the middle to the edge of the cone, in degrees, below 90
    float beam_length = 0;        // metres; 0: none
    float beam = 0;               // how well the beam is seen, from 0 to 1
    float glow = 0;               // the radius of its glow, in metres
    float glow_around = 0;        // how bright that is at least, from wherever one looks, from 0 to 1
    LightPool pool;
    Vec3f pool_along = {1, 0, 0};  // the way that the puddle is long, on that ground
    // Far away a lamp has a halo, which is never smaller than a few pixels of the N64. Near the camera there is none: the glow is
    // seen there. All lamps in view have theirs, up to MOST_HALOS.
    float halo = 0;           // its size: 1 is usual, 0 none
    float halo_strength = 1;  // from 0 to 1
    bool halo_around = false;  // seen from everywhere, not only by whoever looks into the lamp
    bool halo_always = false;  // from near too, to show how large it is
};
constexpr std::size_t MOST_LIGHTS = 256;  // two for each rider of a pack, and more for cars and the road
constexpr std::size_t MOST_HALOS = 512;
constexpr float HALOS_END = 2500;  // metres from the camera

// All windows of a drawing that can shine, by their textures, as the shaders read them. Renderer::windowTable makes one.
using WindowTable = std::vector<std::uint32_t>;

// Everything there is to see. Several views may show the same one.
struct Scene {
    std::vector<Instance> instances;  // models, and meshes such as the ground
    std::vector<BonePose> poses;
    std::vector<Decal> decals;
    std::vector<Sprite> sprites;
    std::vector<Triangle> triangles;
    std::vector<Light> lights;
    std::shared_ptr<const WindowTable> windows;  // that are lit. Null: none
    float window_light = 0;                      // how bright they are, from 0 to 1
    Fog fog;
    Background background;
    Sunlight sunlight;
    SceneWeather weather;
    Rgba tint;           // colours all of it except the background
    double seconds = 0;  // for animated textures
};

struct Camera {
    Vec3d eye;
    Vec3f forward = {0, 1, 0};
    Vec3f up = {0, 0, 1};
    float view_angle = 40;    // from top to bottom, in degrees
    float near_limit = 1;     // nothing nearer is drawn
    float far_limit = 700;    // the original's; the player's settings may look further. 0: no limit
    float stretch = 1.05f;    // the original squeezes its picture: 1.4 wide, shown as 4:3
};

// Lets the camera look at a point.
void lookAt(Camera& camera, const Vec3d& target);

// Which part of the panorama a view shows, if it isn't simply the one that its camera looks at.
struct SkyPart {
    float heading = 0;  // of the camera whose sky it is, in degrees from x to y
    float rise = 0;     // the sine of its pitch
    float width = 1;    // of the sky that this camera sees, times what fits the view's shape
    float left = 0, right = 1;  // the part of that which the view shows
};

// One camera's picture: a whole window, or a player's part of a split screen.
struct View {
    const Scene* scene = nullptr;
    const Scene* only_here = nullptr;  // more things that only this view shows, lights too; its fog and so on don't count
    Camera camera;
    float left = 0, top = 0, right = 1, bottom = 1;  // its part of the picture
    std::optional<SkyPart> sky = std::nullopt;
    Vec3f speed = {};        // of the ride, in metres a second: rain comes towards whoever rides
    bool is_sheltered = false;  // under a roof, where nothing falls
};
