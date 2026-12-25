// Shared by the shaders and the C++ code (through gpu_types.hpp), so it is plain enough for both:
// single numbers only, which lie the same in both. Colours are packed, red in the lowest 8 bits.

// A place in the world is a cell, in whole numbers, and the rest in metres. The difference of two
// places is exact that way, however far from the origin they are.
const float CELL_SIZE = 256.0f;

const uint NO_TEXTURE = 0u;          // a white pixel
const uint FROM_INSTANCE = 1u << 31;  // the other bits: which texture of the instance's set
const uint ONE_TEXTURE = 1u << 31;    // GpuInstance::textures is a texture, not a set
const uint OWN_BONES = 1u << 31;      // GpuInstance::bones is in this frame's bones, not those at rest

// GpuInstance::flags
const uint INSTANCE_NEAR_FOG = 1u;
const uint INSTANCE_FACES_EYE = 2u;
const uint INSTANCE_STILL_TEXTURES = 4u;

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

struct GpuVertex {
    float x, y, z;
    uint normal;  // 10 bits each for x, y, z
    float u, v;
    uint color;
    uint part;  // in the list of parts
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
    uint spare_0, spare_1;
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
    uint spare_0, spare_1;
};

struct GpuTexture {
    uint width, height;
    uint frame_count;
    uint frame_ms;
    uint flags;
    uint spare_0, spare_1, spare_2;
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
    float sky_columns;        // that the view shows
    float strip_width, strip_height;

    uint time_ms;
    uint texture_filter;
    uint smooth_distance;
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
};
