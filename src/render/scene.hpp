// What the game tells the renderer to draw, as plain data. The game fills a Scene each frame and
// chooses the cameras; everything else is the renderer's job. x is across, y ahead, z up; metres.
#pragma once

#include <cstdint>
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
    bool faces_eye = false;     // turns about z in each view until its x axis points to the camera: flat trees
    bool has_near_fog = false;  // see Fog::near_far_limit
    bool textures_stand_still = false;  // animated ones show their first picture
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

// A flat picture that always faces the camera: smoke, sparks, signs over a rider.
struct Sprite {
    TextureId texture;
    Vec3d position;  // of its middle
    float width = 1, height = 1;
    SpriteUnit unit = SpriteUnit::METRES;
    float shrink = 0;  // for SCREEN: how much smaller with the N64's depth; the original uses 0.98
    float turn = 0;    // in radians, counterclockwise
    Rgba color;
    Rgba second_color;
    PictureColors colors = PictureColors::TINTED;
    bool mirror_x = false, mirror_y = false;
    bool hidden_by_nearer = true;  // false: seen through everything
    bool in_fog = false;           // the original's sprites aren't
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
};

// Clouds and mountains far away: pictures side by side in a ring around the camera. As in the original
// they move with the camera's heading and pitch, but don't lean with it. Sizes are in pixels of a view
// that is 240 high.
struct Panorama {
    TextureSetId strips;  // none: no panorama. Going to the right they follow each other
    float strip_width = 80, strip_height = 200;
    float top = -80;                  // when the camera looks straight ahead
    float rows_by_pitch = 200;        // how far it moves for looking up, times the sine of the angle
    float first_heading = 202.5f;     // where the first strip starts, in degrees from x to y
    // How many columns a view shows. 0: as many as keep the shape of the pictures. The original always
    // shows 320, so with two players side by side or on top of each other the sky is stretched.
    float columns = 0;
};

// Behind everything.
struct Background {
    Rgba horizon = {123 / 255.0f, 140 / 255.0f, 206 / 255.0f, 1};
    Rgba above = horizon;
    Panorama panorama;
};

// Everything there is to see. Several views may show the same one.
struct Scene {
    std::vector<Instance> instances;  // models, and meshes such as the ground
    std::vector<BonePose> poses;
    std::vector<Decal> decals;
    std::vector<Sprite> sprites;
    Fog fog;
    Background background;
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
    const Scene* only_here = nullptr;  // more things that only this view shows; its fog and so on don't count
    Camera camera;
    float left = 0, top = 0, right = 1, bottom = 1;  // its part of the picture
    std::optional<SkyPart> sky = std::nullopt;
};
