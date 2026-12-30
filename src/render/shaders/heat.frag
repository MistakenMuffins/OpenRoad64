#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
#include "camera.glsl"
#include "weather.glsl"

// Hot air bends the light: once more over a finished view on its way to the window, but each place shows what is a little beside
// it. Only far away, and in the sky only right above the horizon.
const float BEGINS = 50.0, IS_FULL = 220.0;  // metres
const float HIGHEST = 0.09;                  // over the horizon, as the tangent of the angle
const vec2 SWING = vec2(1.6, 1.1);           // of the N64's pixels, 240 to a view's height
const vec2 WAVE = vec2(13.0, 4.0);           // the same
const float RISES = 5.0;                     // waves in a second

layout(location = 0) in vec2 in_uv;

layout(location = 0) out vec4 out_color;

float farPart(GpuView view, ivec2 pixel) {
    const float depth = texelFetch(pictures[view.depth_picture], ivec3(pixel, 0), 0).r;  // 0: the sky
    return depth > 0.0 ? smoothstep(BEGINS, IS_FULL, view.near_limit / depth) : 1.0;
}

void main() {
    GpuView view = draw.view.view;
    const vec2 whole = vec2(textureSize(pictures[draw.texture], 0).xy);
    const vec2 first = vec2(view.picture_left, view.picture_top), size = vec2(view.picture_width, view.picture_height);
    const vec2 here = in_uv * whole;
    const vec2 at = (here - first) / size;  // in the view, from 0 to 1

    const vec3 way = toAhead(view) + toRight(view) * (at.x * 2.0 - 1.0) / view.zoom_x - toUp(view) * (at.y * 2.0 - 1.0) / view.zoom_y;
    const float over_horizon = way.z / max(length(way.xy), 1e-4);
    const float strength = view.heat * (1.0 - smoothstep(0.0, HIGHEST, over_horizon)) * farPart(view, ivec2(clamp(here, first, first + size - 1.0)));

    const float row = size.y / 240.0;  // one of the N64's pixels
    const vec2 wave = (here - first) / row / WAVE + vec2(0.0, float(view.time_ms % 600000u) * 0.001 * RISES);
    const vec2 swing = (vec2(hills(wave), hills(wave * vec2(1.3, 0.8) + 57.0)) * 2.0 - 1.0) * SWING * row * strength;
    // What is near stays as it is, and doesn't get into what is behind it.
    const vec2 there = clamp(here + swing, first + 0.5, first + size - 0.5);
    const vec2 from = mix(here, there, farPart(view, ivec2(there)));
    const uint which = draw.smooth_picture != 0u || strength > 0.0 ? SAMPLER_SMOOTH : 0u;
    out_color = vec4(textureLod(sampler2DArray(pictures[draw.texture], samplers[which]), vec3(from / whole, 0.0), 0.0).rgb, 1.0);
}
