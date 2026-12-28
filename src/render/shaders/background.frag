#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
#include "texture.glsl"
#include "weather.glsl"

const float VIEW_ROWS = 240.0;

// The sun's and the moon's disc, made of blocks as on a small picture.
const float DISC_SIZE = 0.05;    // the tangent of half its angle
const float DISC_BLOCKS = 5.0;   // in half of it
const float GLOW_SIZE = 3.0;     // times the disc's
const float GLOW_STEPS = 5.0;
const float GLOW = 0.6;

const float STAR_SIZE = 0.0035;  // in radians; about one of the N64's pixels
const float STARS_OF_ALL = 0.0011;

layout(location = 0) in vec3 in_direction;
layout(location = 1) in vec2 in_at;

layout(location = 0) out vec4 out_color;

// The original's sky is one solid picture with its clouds. What is so much bluer than red is open sky.
const float CLOUD_BLUE = 0.1;
const float SKY_BLUE = 0.25;

vec3 addDisc(GpuView view, vec3 color, vec3 ahead) {
    const vec3 to_light = vec3(view.to_light_x, view.to_light_y, view.to_light_z);
    const float along = dot(ahead, to_light);
    if (along <= 0.0) {
        return color;
    }
    const vec3 right = normalize(cross(to_light, vec3(0.0, 0.0, 1.0)) + vec3(1e-6, 0.0, 0.0));
    const vec2 at = vec2(dot(ahead, right), dot(ahead, cross(right, to_light))) / (along * DISC_SIZE);
    const float from_middle = length((floor(at * DISC_BLOCKS) + 0.5) / DISC_BLOCKS);
    const vec4 disc = unpackUnorm4x8(view.disc_color);
    if (from_middle < 1.0) {
        return mix(color, disc.rgb, disc.a);
    }
    const float glow = ceil(max(1.0 - (from_middle - 1.0) / (GLOW_SIZE - 1.0), 0.0) * GLOW_STEPS) / GLOW_STEPS;
    return mix(color, disc.rgb, disc.a * GLOW * glow * glow);
}

vec3 addStars(GpuView view, vec3 color, vec3 ahead) {
    const uvec2 cell = uvec2(ivec2(floor(vec2(atan(ahead.y, ahead.x) * sqrt(max(1.0 - ahead.z * ahead.z, 0.0)), asin(ahead.z)) / STAR_SIZE)) + 4096);
    // Any mix of the two numbers that looks like chance.
    uint mixed = cell.x * 1597334677u ^ cell.y * 3812015801u;
    mixed = (mixed ^ mixed >> 15) * 2246822519u;
    mixed ^= mixed >> 13;
    const float chance = float(mixed & 0xFFFFFu) / float(0xFFFFFu);
    const float bright = 0.4 + 0.6 * float(mixed >> 24) / 255.0;
    return chance < STARS_OF_ALL && ahead.z > 0.0 ? color + view.stars * bright : color;
}

const float CLOUD_BLOCKS = 14.0;  // in one of their hills
const float CLOUD_SHADES = 7.0;

// Dark clouds that hide more and more of the sky.
vec3 addClouds(GpuView view, vec3 color, vec3 ahead) {
    const vec2 at = floor((ahead.xy / (max(ahead.z, 0.0) + 0.18) * 1.6 + vec2(view.clouds_moved_x, view.clouds_moved_y)) * CLOUD_BLOCKS) / CLOUD_BLOCKS;
    const float thick = hills(at) * 0.55 + hills(at * 2.3 + 7.0) * 0.3 + hills(at * 5.1 + 3.0) * 0.15;
    const float hidden = clamp((thick - 1.0 + view.clouds * 1.35) * 5.0, 0.0, 1.0);
    const float shade = floor((1.25 - thick * 0.75) * CLOUD_SHADES) / CLOUD_SHADES;
    return mix(color, unpackUnorm4x8(view.cloud_color).rgb * shade, hidden);
}

// Lightning, from the clouds down to the ground.
vec3 addBolt(GpuView view, vec3 color, vec3 ahead) {
    const float BLOCK = 0.006;
    const float TOP = 0.42;
    const float row = floor(ahead.z / BLOCK);
    const float turned = atan(ahead.y, ahead.x) - view.bolt_heading;
    const float column = turned - 6.2831853 * round(turned / 6.2831853);
    const int shape = int(view.bolt_shape % 1000u) * 4;
    const float way = (zigzag(row * 0.08, shape) - 0.5) * 0.22 + (zigzag(row * 0.3, shape + 1) - 0.5) * 0.07;
    const float branch = way + (0.4 + zigzag(row * 0.25, shape + 2)) * max(0.24 - ahead.z, 0.0);
    const float beside = abs(floor((column - way) / BLOCK));
    const bool is_branch = ahead.z < 0.24 && ahead.z > 0.08 && floor((column - branch) / BLOCK) == 0.0;
    if (ahead.z > TOP || ahead.z < 0.0 || (beside > 3.0 && !is_branch)) {
        return color;
    }
    return mix(color, vec3(0.92, 0.94, 1.0), view.bolt * (is_branch ? 0.6 : beside < 1.5 ? 1.0 : 0.35));
}

void main() {
    GpuView view = draw.view.view;
    const float height = clamp(normalize(in_direction).z, 0.0, 1.0);
    vec3 color = mix(unpackUnorm4x8(view.horizon), unpackUnorm4x8(view.above), height).rgb;
    const bool has_sky_light = (view.light_use & LIGHT_BY_NORMALS) != 0u;
    const bool has_light = view.light_use != 0u;
    float open = 1.0;  // how much of the sky behind the clouds is seen

    const vec2 ring = vec2(view.sky_left + in_at.x * view.sky_columns, in_at.y * VIEW_ROWS - view.sky_top) /
                      vec2(view.strip_width, view.strip_height);
    if (view.sky_count > 0u && ring.y >= 0.0 && ring.y < 1.0) {
        const uint strip = uint(int(floor(ring.x)) % int(view.sky_count));
        const uint id = view.texture_sets.at[view.sky_set + strip];
        // Each strip ends with its own pixels, so none may come from its other side.
        const vec2 edge = 0.5 / vec2(view.textures.at[id].width, view.textures.at[id].height);
        const vec2 uv = clamp(vec2(fract(ring.x), ring.y), edge, 1.0 - edge);
        const vec4 texel = readTextureStep(view.textures, id, uv, dFdx(ring), dFdy(ring), view.time_ms, view.texture_filter,
                                           view.smooth_distance != 0u);
        open = mix(1.0, clamp((texel.b - texel.r - CLOUD_BLUE) / (SKY_BLUE - CLOUD_BLUE), 0.0, 1.0), texel.a);
        color = mix(color, has_light ? texel.rgb * unpackUnorm4x8(view.sky_light).rgb : texel.rgb, texel.a);
    }
    if (has_sky_light && open > 0.0) {
        const vec3 ahead = normalize(in_direction);
        color = mix(color, addDisc(view, view.stars > 0.0 ? addStars(view, color, ahead) : color, ahead), open);
    }
    if (view.has_weather != 0u) {
        const vec3 ahead = normalize(in_direction);
        if (view.clouds > 0.0) {
            color = addClouds(view, color, ahead);
        }
        if (view.bolt > 0.0) {
            color = addBolt(view, color, ahead);
        }
        color = mix(color, unpackUnorm4x8(view.fog_color).rgb, clamp(2.0 * view.haze * (1.5 - height * (1.0 - view.haze) * 2.0), 0.0, 1.0));
    }
    out_color = vec4(color, 1.0);
}
