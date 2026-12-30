// Shared by the shaders and the C++ code (through gpu_types.hpp), so it is plain enough for both:
// single numbers and rows of them only, which lie the same in both. Colours are packed, red in the lowest 8 bits.

// A place in the world is a cell, in whole numbers, and the rest in metres. The difference of two
// places is exact that way, however far from the origin they are.
const float CELL_SIZE = 256.0f;

const uint NO_TEXTURE = 0u;          // a white pixel
const uint FROM_INSTANCE = 1u << 31;  // the other bits: which texture of the instance's set
const uint PART_IS_ROAD = 1u << 30;   // in GpuPart::texture
const uint PART_HAS_SEED = 1u << 29;  // the same: the alpha of its corners is Mesh::Part::has_seed's number
const uint ONE_TEXTURE = 1u << 31;    // GpuInstance::textures is a texture, not a set
const uint OWN_BONES = 1u << 31;      // GpuInstance::bones is in this frame's bones, not those at rest

// GpuInstance::flags
const uint INSTANCE_NEAR_FOG = 1u;
const uint INSTANCE_FACES_EYE = 2u;
const uint INSTANCE_STILL_TEXTURES = 4u;
const uint INSTANCE_ONE_SHADE = 8u;
const uint INSTANCE_IGNORES_LIGHT = 16u;
const uint INSTANCE_DARK_BLINKERS = 32u;
// In the time for animated textures: they show their dark frame, if they have one.
const uint DARK_BLINKERS = 0x80000000u;
// What model.vert gives model.frag for those instead of how far the surface faces up.
const float IGNORES_LIGHT = -2.0f;

// GpuView::light_use; 0 is the original, which has the same light from everywhere
const uint LIGHT_SHADES = 1u;      // `around` and `direct` count
const uint LIGHT_BY_NORMALS = 2u;  // and what faces the sun is brighter, with the sky's colours by the time of day

// A view is divided into tiles, and each knows which lamps can reach it: see lamp_tiles.hpp
const uint LAMP_TILES_ACROSS = 48u;
const uint LAMP_TILES_DOWN = 27u;
const uint LAMP_TILE_PART = 8u;  // so many numbers have a bit for each lamp: see MOST_LIGHTS
const uint LAMP_TILE_NUMBERS = 2u * LAMP_TILE_PART;  // first the lamps that light surfaces there, then those with a puddle there
const uint LAMP_MAPS_ACROSS = 4u;   // the lamps' shadow map is divided into so many parts, and down as well
const float POOL_DEEPEST = 4.0f;    // a lamp's puddle ends on ground that is so many times further below it than its floor

const uint MOST_CLOUD_LAYERS = 8u;  // of the new clouds

const uint TEXTURE_REPEATS = 1u;

const uint FILTER_N64 = 0u;
const uint FILTER_SMOOTH = 1u;
const uint FILTER_SHARP = 2u;

// PictureColors
const uint COLORS_TINTED = 0u;
const uint COLORS_TWO = 1u;
const uint COLORS_SHAPE = 2u;

const uint SPRITE_IN_METRES = 4u;  // the lowest bits are PictureColors
const uint SPRITE_ON_TOP = 8u;
const uint SPRITE_IN_FOG = 16u;
const uint SPRITE_CUT_OUT = 32u;
const uint SPRITE_STANDS = 64u;  // see Sprite::stands_along
const uint SPRITE_IGNORES_LIGHT = 128u;
const uint SPRITE_CATCHES_LIGHT = 256u;  // see Sprite::catches_light
// Three in a row are the corners of a triangle: their place, their colour, and u and v as width and height.
const uint SPRITE_TRIANGLE = 512u;

// A cloud that catches light is drawn as a grid, while there are lamps: see fog_lamps.glsl
const uint FOG_SQUARES_ACROSS = 10u;
const uint FOG_SQUARES_DOWN = 6u;
const uint FOG_ROW_CORNERS = 2u * (FOG_SQUARES_ACROSS + 1u) + 2u;
const uint FOG_GRID_CORNERS = FOG_ROW_CORNERS * FOG_SQUARES_DOWN;

// A lamp in the air, see beam.vert: two triangles for its glow, then its beam, a cone of bands with as many sides.
const int GLOW_CORNERS = 6;
const int BEAM_SIDES = 12;
const int BEAM_BANDS = 8;
const int LAMP_CORNERS = GLOW_CORNERS + BEAM_BANDS * BEAM_SIDES * 6;

// Rain and snow fall in a box around the camera that is so large, in metres, and all such boxes are alike. CELL_SIZE is a
// multiple of it.
const float FALLING_BOX = 32.0f;

const uint PIECE_SHIFT = 27u;

struct GpuVertex {
    float x, y, z;
    uint normal;  // 10 bits each for x, y, z
    float u, v;
    uint color;
    uint part;  // in the list of parts, and above PIECE_SHIFT the number of its loose piece
};

struct GpuPart {
    uint texture;
    uint bone;  // from the instance's first
};

// The first three rows of a matrix.
struct GpuBone {
    float xx, xy, xz, x;
    float yx, yy, yz, y;
    float zx, zy, zz, z;
};

struct GpuInstance {
    int cell_x, cell_y, cell_z;
    uint light;
    float x, y, z;
    uint glow;
    float turn_x, turn_y, turn_z, turn_w;
    float scale_x, scale_y, scale_z;
    uint textures;
    uint bones;
    uint flags;
    float radius;  // of a sphere around it
    uint hidden_pieces;  // a bit for each
};

struct GpuSprite {
    int cell_x, cell_y, cell_z;
    uint color;
    float x, y, z;
    uint second_color;
    float width, height;  // below 0: mirrored
    float turn;
    float shrink;
    uint texture;
    uint flags;
    float along_x, along_y;  // with SPRITE_STANDS
};

struct GpuTexture {
    uint width, height;
    uint frame_count;
    uint frame_ms;
    uint flags;
    uint dark_frame;  // its number; 0: there is none
    uint spare_0, spare_1;
};

struct GpuLight {
    int cell_x, cell_y, cell_z;
    uint color;
    float x, y, z;
    float reach;
    float to_x, to_y, to_z;  // where it shines
    float edge;              // the cosine of the angle from the middle of its cone to the edge
    float brightness;
    float beam_length, beam;
    float glow;
    float pool_ahead;                // from under the lamp to the middle of its puddle
    float pool_along_x, pool_along_y, pool_along_z;  // on the floor that the puddle would lie on
    float pool_up_x, pool_up_y, pool_up_z;           // of that floor
    float pool_half_width, pool_half_length;
    float pool;                      // how bright the puddle is; 0: none
    float pool_height;               // of the lamp over that floor
    float glow_around;               // see Light
    // The world as the lamp sees it, for its shadows: see shadow_maps.hpp. Its GpuView has right, up and ahead as the lamp shines.
    // It is an address in two halves, as the shader compiler can't follow lamps that know views that know lamps.
    uint shadow_view_low, shadow_view_high;
    uint shadow_tile;     // which part of the lamps' map
    float shadow;         // how dark its shadows are, from 0 to 1; 0: it has no map
};

// Of a lamp far away, see halo.vert.
struct GpuHalo {
    int cell_x, cell_y, cell_z;
    uint color;
    float x, y, z;
    float strength;
    float radius;  // in the N64's pixels
    float nearer;  // what is less than so many metres before the lamp doesn't hide it, such as its own glass
    uint spare_0, spare_1;
};

// A corner of a flat picture.
struct GpuCorner {
    float x, y;  // -1 to 1 across the picture, y down
    float u, v;
    uint color;
    uint second_color;
    uint texture;
    uint colors;  // PictureColors
};

#ifdef GL_core_profile
layout(buffer_reference, std430, buffer_reference_align = 16) readonly buffer Vertices { GpuVertex at[]; };
layout(buffer_reference, std430, buffer_reference_align = 8) readonly buffer Parts { GpuPart at[]; };
layout(buffer_reference, std430, buffer_reference_align = 16) readonly buffer Bones { GpuBone at[]; };
layout(buffer_reference, std430, buffer_reference_align = 16) readonly buffer Instances { GpuInstance at[]; };
layout(buffer_reference, std430, buffer_reference_align = 16) readonly buffer Sprites { GpuSprite at[]; };
layout(buffer_reference, std430, buffer_reference_align = 16) readonly buffer Textures { GpuTexture at[]; };
layout(buffer_reference, std430, buffer_reference_align = 16) readonly buffer Lights { GpuLight at[]; };
layout(buffer_reference, std430, buffer_reference_align = 16) readonly buffer Halos { GpuHalo at[]; };
layout(buffer_reference, std430, buffer_reference_align = 16) readonly buffer Corners { GpuCorner at[]; };
layout(buffer_reference, std430, buffer_reference_align = 4) readonly buffer Numbers { uint at[]; };
#endif

struct GpuView {
    ADDRESS_OF(Vertices) vertices;
    ADDRESS_OF(Parts) parts;
    ADDRESS_OF(Bones) rest_bones;
    ADDRESS_OF(Bones) frame_bones;
    ADDRESS_OF(Instances) instances;
    ADDRESS_OF(Sprites) sprites;
    ADDRESS_OF(Textures) textures;
    ADDRESS_OF(Numbers) texture_sets;  // lists of textures, one after the other
    ADDRESS_OF(Numbers) drawn;  // the numbers of the instances and sprites in view, in the order of drawing
    ADDRESS_OF(Numbers) windows;  // see WindowTable

    // Where the camera is, and the length 1 vectors to its right, up and ahead.
    int eye_cell_x, eye_cell_y, eye_cell_z;
    float eye_x, eye_y, eye_z;
    float right_x, right_y, right_z;
    float up_x, up_y, up_z;
    float ahead_x, ahead_y, ahead_z;

    float zoom_x, zoom_y;  // 1 / tangent of half the view angle
    float near_limit;
    float far_limit;  // infinite if there is none
    float row_x, row_y;  // the size of one of the N64's pixels, from -1 to 1 across the view

    // The N64's depth, from 0 to 1, is depth_full - depth_near / distance.
    float depth_full, depth_near;
    // Fog is fog_full - fog_near / distance, from 0 to 1.
    float fog_full, fog_near;
    float near_fog_full, near_fog_near;  // for instances with INSTANCE_NEAR_FOG
    uint fog_color;
    uint tint;
    uint horizon, above;

    // The sky's pictures, side by side in a ring. Sizes are in the N64's pixels, 240 to a view's height.
    uint sky_set, sky_count;  // in texture_sets
    float sky_left, sky_top;  // of the view in the ring, and of the ring in the view
    float sky_columns;        // that the view shows; with sky_is_still those of one radian, and sky_left is the ring's place at heading 0
    float strip_width, strip_height;
    // The new clouds, in rings of their own before that one; 0: the original's.
    uint cloud_layer_count;
    uint cloud_sets[MOST_CLOUD_LAYERS];      // in texture_sets, with sky_count pictures each
    float cloud_amounts[MOST_CLOUD_LAYERS];  // how far each has come, from 0 to 1
    float cloud_ways[MOST_CLOUD_LAYERS];     // how far the wind has moved it, in the N64's pixels

    uint time_ms;
    uint texture_filter;
    uint smooth_distance;

    // The sun, or at night the moon.
    uint light_use;
    uint sky_light;  // the panorama's colours are multiplied with it
    uint disc_color;
    float stars;  // how bright
    float to_light_x, to_light_y, to_light_z;
    float around_red, around_green, around_blue;
    float direct_red, direct_green, direct_blue;  // on what faces the light

    // The shadows: the world as the sun sees it, without perspective, in a picture that only has depth.
    // Its GpuView has right, up and ahead as the sun looks, zoom_x and zoom_y for 1 / half its width, and
    // depth_near for how much the depth changes in a metre.
    ADDRESS_OF(Views) shadow_view;
    ADDRESS_OF(Lights) lights;  // the lamps near the view
    ADDRESS_OF(Numbers) lamp_tiles;  // row by row from the top left
    uint shadow_map;  // in the list of textures; NO_TEXTURE: there are no shadows
    uint light_count;
    uint lamp_map;  // of the lamps that throw shadows, in the list of textures
    uint sky_is_still;  // the clouds have their place in the world, like all that is far away

    // The weather.
    uint has_weather;
    uint rain_count, snow_count;  // drops and flakes around the camera
    uint falling_color;
    float rain_moved_x, rain_moved_y, rain_moved_z;  // how far all of it has fallen, in metres
    float snow_moved_x, snow_moved_y, snow_moved_z;
    float rain_way_x, rain_way_y, rain_way_z;  // in a second, as seen from the camera
    float clouds;  // how much of the sky they cover, from 0 to 1
    float clouds_moved_x, clouds_moved_y;
    uint cloud_color;
    float haze;    // how much of the sky the fog hides
    float wet;     // the road, from 0 to 1
    float heat;    // of the air over the ground, from 0 to 1
    float white;   // the ground with snow
    float bolt;    // how bright the lightning in the sky is
    float bolt_heading;  // in radians, from x to y
    uint bolt_shape;     // any number: each looks different

    // The lit windows.
    uint window_count;   // so many textures are in `windows`; 0: none is lit
    float window_light;  // how bright, from 0 to 1

    // From a pixel of the picture to its lamp tile.
    float tiles_left, tiles_top;  // the view's first pixel
    float tiles_x, tiles_y;       // so many tiles for each pixel

    // The halos, which are drawn when all else is there.
    ADDRESS_OF(Halos) halos;
    uint depth_picture;  // of the whole picture, in the list of textures
    float picture_left, picture_top, picture_width, picture_height;  // the view's part of it, in pixels
};

// What changes between draws.
struct GpuDraw {
    ADDRESS_OF(Views) view;
    ADDRESS_OF(Corners) corners;
    ADDRESS_OF(Textures) textures;
    uint texture;  // of the finished views, for the window
    uint smooth_picture;
    uint texture_filter;
    uint time_ms;
    uint whole_picture;  // see window_spread.frag
    uint spare_0;
};
