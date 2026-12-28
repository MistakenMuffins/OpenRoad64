#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
#include "texture.glsl"
#include "camera.glsl"
#include "one_lamp.glsl"
#include "fog_lamps.glsl"

layout(location = 0) in vec2 in_uv;
layout(location = 1) flat in uint in_sprite;
layout(location = 2) flat in uvec4 in_lamps;
layout(location = 3) in vec2 in_corner;

layout(location = 0) out vec4 out_color;

const float FOG_SQUARE = 1.2;       // metres: a cloud's light is worked out at the corners of such squares, as the N64 would do it
const float ABOVE_GROUND = 1.5;     // metres, over which the light begins, or one would see the line where the cloud goes into the ground
const float GROUND_BELOW = 0.425;   // of its height, from its middle: (1 - SUNK) / 2 of fog_clouds.cpp

// `offset`: from its middle, in metres to the right and down.
vec3 fogLightAt(GpuView view, GpuSprite sprite, vec2 offset) {
    const vec3 middle = fromCamera(view, ivec3(sprite.cell_x, sprite.cell_y, sprite.cell_z), vec3(sprite.x, sprite.y, sprite.z));
    return lightInFog(view, in_lamps, middle + vec3(sprite.along_x, sprite.along_y, 0.0) * offset.x - vec3(0.0, 0.0, offset.y));
}

// Mixed between three corners, as in a triangle of the N64.
vec3 fogLight(GpuView view, GpuSprite sprite) {
    const vec2 size = abs(vec2(sprite.width, sprite.height));
    const vec2 offset = (in_corner - 0.5) * size;
    const vec2 corner = floor(offset / FOG_SQUARE);
    const vec2 part = offset / FOG_SQUARE - corner;
    const vec2 between = part.x > part.y ? vec2(1.0, 0.0) : vec2(0.0, 1.0);
    const float most = max(part.x, part.y), least = min(part.x, part.y);
    const vec3 light = fogLightAt(view, sprite, corner * FOG_SQUARE) * (1.0 - most) + fogLightAt(view, sprite, (corner + between) * FOG_SQUARE) * (most - least) +
                       fogLightAt(view, sprite, (corner + 1.0) * FOG_SQUARE) * least;
    return light * clamp((size.y * GROUND_BELOW - offset.y) / ABOVE_GROUND, 0.0, 1.0);
}

void main() {
    GpuView view = draw.view.view;
    const GpuSprite sprite = view.sprites.at[in_sprite];
    vec4 texel = readTexture(view.textures, sprite.texture, in_uv, view.time_ms, view.texture_filter, view.smooth_distance != 0u);
    if ((sprite.flags & SPRITE_CUT_OUT) != 0u) {
        const float sharp = clamp((texel.a - 0.5) / max(fwidth(texel.a), 1e-4) + 0.5, 0.0, 1.0);
        texel.a = view.texture_filter == FILTER_N64 ? texel.a : sharp;
    }
    vec4 color = colorPicture(texel, unpackUnorm4x8(sprite.color), unpackUnorm4x8(sprite.second_color), sprite.flags & 3u);
    if ((sprite.flags & SPRITE_IGNORES_LIGHT) == 0u) {
        color.rgb *= unpackUnorm4x8(view.tint).rgb;
    }
    if (in_lamps.x != NO_LAMP) {
        color.rgb = min(color.rgb + fogLight(view, sprite) * smoothstep(0.0, 0.5, texel.a), vec3(1.0));
    }
    if ((sprite.flags & SPRITE_IN_FOG) != 0u) {
        const float fog = clamp(view.fog_full - view.fog_near * gl_FragCoord.w, 0.0, 1.0);
        color.rgb = mix(color.rgb, unpackUnorm4x8(view.fog_color).rgb, fog);
    }
    out_color = color;
}
