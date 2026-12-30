#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
#include "texture.glsl"
#include "shadow.glsl"
#include "weather.glsl"
#include "camera.glsl"
#include "one_lamp.glsl"
#include "lamps.glsl"
#include "windows.glsl"

// How the alpha is used.
const int SOLID = 0;
const int CUT_OUT = 1;        // holes
const int CUT_OUT_SMOOTH = 2;  // the same with anti-aliasing: the alpha chooses how many samples are there
const int SEE_THROUGH = 3;
layout(constant_id = 1) const int ALPHA_USE = SOLID;
const float EDGE = 0.5;  // of a hole
const float N64_EDGE = 0.125;

layout(location = 0) in vec2 in_uv;
layout(location = 1) in vec4 in_light;
layout(location = 2) flat in vec4 in_glow;
layout(location = 3) flat in uint in_texture;
layout(location = 4) in vec4 in_sun;
layout(location = 5) flat in vec2 in_fog;
layout(location = 6) flat in uint in_time_ms;
layout(location = 7) in vec4 in_ground;
layout(location = 8) flat in uint in_is_road;
layout(location = 9) flat in uint in_seed;  // of the building
layout(location = 10) flat in float in_apart;  // see lampReaches()

layout(location = 0) out vec4 out_color;

const float PATCH = 0.5;         // of snow, and of water on a wet road, in metres
const float PATCHES_SEEN = 45.0;  // further away their mean is enough, or they would flicker
const float GLOW_BEGINS = 15.0, GLOW_IS_FULL = 70.0;  // metres to a window whose light goes beyond its wall
// Riders in a pack are lit by many lamps at once: together with the daylight these make nothing brighter than so many times a clear day.
const float BRIGHTEST = 1.1;
const float BRIGHTEST_POOLS = 0.9;  // of all puddles at one place on the ground
const vec3 SNOW = vec3(0.86, 0.9, 1.0);

// How much of a place is covered if so much of all is: blocks nearby, and far away the mean.
float coveredPart(GpuView view, float part, float block) {
    const vec2 at = (in_ground.xy + vec2(view.eye_x, view.eye_y)) / block;
    const float is_here = hills(floor(at * 2.0) / 5.0 + 0.1) * 0.7 + chanceAt(ivec2(floor(at)) & 511) * 0.3 < part * 1.1 - 0.05 ? 1.0 : 0.0;
    return mix(is_here, part, clamp(length(in_ground.xyz) / PATCHES_SEEN * 1.5 - 0.5, 0.0, 1.0));
}

// Snow on what faces up. Less stays on the road, so that it can be seen.
vec3 addSnow(GpuView view, vec3 color) {
    const float lies = view.white * smoothstep(0.5, 0.85, in_ground.w) * (in_is_road != 0u ? 0.35 : 1.0);
    const float shade = clamp(dot(in_light.rgb, vec3(0.45)), 0.45, 0.95);
    return lies > 0.0 ? mix(color, SNOW * shade, coveredPart(view, lies, PATCH) * (in_is_road != 0u ? 0.6 : 0.92)) : color;
}

// Wet ground is darker, and in the puddles on the road one sees the sky.
vec3 addWater(GpuView view, vec3 color) {
    color *= 1.0 - (in_is_road != 0u ? 0.35 : 0.15) * view.wet;
    if (in_is_road != 0u) {
        const float flat_look = 1.0 - clamp(-normalize(in_ground.xyz).z, 0.0, 1.0);
        const vec3 sky = mix(unpackUnorm4x8(view.horizon).rgb, unpackUnorm4x8(view.cloud_color).rgb, view.clouds);
        const float puddle = 0.3 + 0.7 * coveredPart(view, view.wet * 0.5, PATCH);
        color = mix(color, sky, view.wet * puddle * 0.6 * flat_look * flat_look * flat_look * flat_look);
    }
    return color;
}

// Hot air over a road mirrors the sky, so that far away it seems wet. The places lie still while one comes nearer, and go out.
vec3 addMirage(GpuView view, vec3 color) {
    const float metres = length(in_ground.xyz);
    const float flat_look = 1.0 - smoothstep(0.012, 0.045, clamp(-in_ground.z / metres, 0.0, 1.0));
    const vec2 at = (in_ground.xy + vec2(view.eye_x, view.eye_y) + vec2(view.eye_cell_x, view.eye_cell_y) * CELL_SIZE) / 14.0;
    const float place = smoothstep(0.3, 0.6, hills(at));
    const vec3 sky = unpackUnorm4x8(view.horizon).rgb * (view.light_use != 0u ? unpackUnorm4x8(view.sky_light).rgb : vec3(1.0));
    return mix(color, sky, view.heat * 0.8 * place * flat_look * smoothstep(60.0, 130.0, metres));
}

void main() {
    GpuView view = draw.view.view;
    const vec4 texel = readTexture(view.textures, in_texture, in_uv, in_time_ms, view.texture_filter, view.smooth_distance != 0u);

    // The original's formula. It has no lamps: the light is the colour of the ground, or for the
    // ground itself that of its corners.
    vec4 color = texel * in_light + in_glow;

    if (view.white > 0.0) {
        color.rgb = addSnow(view, color.rgb);
    }

    // Our own: the sun, worked out at the corners as the N64 does it.
    const bool has_light = in_ground.w > IGNORES_LIGHT + 0.5;  // it isn't quite the same any more between the corners
    vec3 light = vec3(1.0);
    if (has_light && view.light_use != 0u) {
        const float reaches = view.shadow_map != NO_TEXTURE ? sunReaches(view.shadow_map, in_sun.xyz) : 1.0;
        light = vec3(view.around_red, view.around_green, view.around_blue) +
                vec3(view.direct_red, view.direct_green, view.direct_blue) * in_sun.w * reaches;
    }
    vec3 pools = vec3(0.0);
    if (has_light && view.light_count > 0u) {
        const vec3 side = cross(dFdx(in_ground.xyz), dFdy(in_ground.xyz));
        vec3 normal = dot(side, side) > 0.0 ? normalize(side) : vec3(0.0, 0.0, 1.0);
        normal = dot(normal, in_ground.xyz) > 0.0 ? -normal : normal;
        if (in_ground.w >= 0.0 && normal.z >= GROUND) {  // the world itself, not what moves about
            pools = capLight(poolsAt(view, in_ground.xyz), BRIGHTEST_POOLS);
        } else {
            const float room = max(BRIGHTEST - max(max(light.r, light.g), light.b), 0.05);
            light += capLight(lampsAt(view, in_ground.xyz, normal, in_apart), room);
        }
    }
    color.rgb = color.rgb * light + pools;
    float window_light = 0.0;
    if (view.window_count > 0u) {
        const vec4 window = windowsAt(view, in_texture, in_uv, in_seed);
        // The frames and curtains stay a little darker than the rest.
        color.rgb = color.rgb * (1.0 - window.a) + window.rgb * mix(1.0, 0.75 + 0.5 * dot(texel.rgb, vec3(0.333)), window.a);
        window_light = window.a * smoothstep(GLOW_BEGINS, GLOW_IS_FULL, 1.0 / gl_FragCoord.w);
    }
    if (view.wet > 0.0 && in_ground.w > 0.7) {
        color.rgb = addWater(view, color.rgb);
    }
    if (view.heat > 0.0 && in_is_road != 0u) {
        color.rgb = addMirage(view, color.rgb);
    }

    if (ALPHA_USE == CUT_OUT) {
        if (view.texture_filter == FILTER_N64) {
            // As the N64: the alpha is the covered part of the pixel, the rest shows what is behind.
            if (texel.a < N64_EDGE) {
                discard;
            }
            color.a = texel.a;
        } else {
            if (texel.a < EDGE) {
                discard;
            }
            color.a = 1.0;
        }
    } else if (ALPHA_USE == CUT_OUT_SMOOTH) {
        if (view.texture_filter == FILTER_N64) {
            color.a = texel.a < N64_EDGE ? 0.0 : texel.a;
        } else {
            // One screen pixel wide, however blurred the texture is there.
            color.a = clamp((texel.a - EDGE) / max(fwidth(texel.a), 1e-4) + 0.5, 0.0, 1.0);
        }
    }

    const float fog = clamp(in_fog.x - in_fog.y * gl_FragCoord.w, 0.0, 1.0);
    color.rgb = mix(min(color.rgb, 1.0) * (has_light ? unpackUnorm4x8(view.tint).rgb : vec3(1.0)), unpackUnorm4x8(view.fog_color).rgb, fog);
    if (ALPHA_USE == SOLID) {
        color.a = window_light * (1.0 - fog);  // for the glow around it, see window_light.frag
    }
    out_color = color;
}
