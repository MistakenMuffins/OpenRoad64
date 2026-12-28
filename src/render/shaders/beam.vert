#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
#include "camera.glsl"
#include "one_lamp.glsl"

// A lamp in the air: its glow, and its beam as a cone of a few bands, each a little weaker than the one before. The look of
// the cones is that of our Atmos mod for the recompiled game.
const float LAMP_RADIUS = 0.05;      // metres
const float BEAM_WIDTH = 0.45;       // of the lit cone's, or it would hide the road
const float BEFORE_LAMP = 0.12;      // the glow is at least so much nearer to the camera, so that the lamp doesn't cut it
const float MOST_BEFORE = 1.0;       // or a large one would be seen through walls
const float MOST_BEFORE_AROUND = 4.0;  // the same for a glow without a lamp, such as a large one on a blimp, or its hull would cut it
const float LEAST_GLOW = 1.5;        // of the N64's pixels, however far away
const float SEEN_ASIDE = 0.3;        // of the glow, from beside the lamp

layout(location = 0) flat out vec4 out_color;
layout(location = 1) out vec2 out_at;  // in the glow, from -1 to 1
layout(location = 2) flat out uint out_is_glow;  // 1: of a lamp, 2: without one

void main() {
    GpuView view = draw.view.view;
    const GpuLight lamp = view.lights.at[gl_InstanceIndex];
    const vec3 place = lampPlace(view, lamp);
    const vec3 to = vec3(lamp.to_x, lamp.to_y, lamp.to_z);
    const vec3 color = unpackUnorm4x8(lamp.color).rgb;
    const float away = max(length(place), 0.01);
    out_at = vec2(0.0);
    out_is_glow = 0u;
    float strength;
    if (gl_VertexIndex < GLOW_CORNERS) {
        const int corner = gl_VertexIndex < 3 ? gl_VertexIndex : gl_VertexIndex - 2;  // 0 1 2, 1 2 3
        out_at = vec2(corner & 1, corner >> 1) * 2.0 - 1.0;
        out_is_glow = lamp.glow_around > 0.0 ? 2u : 1u;
        // The most for whoever looks into the lamp, nothing from behind it.
        const float looks_in = dot(to, -place) / away;
        strength = looks_in < 0.0 ? SEEN_ASIDE * max(1.0 + looks_in * 3.0, 0.0) : mix(SEEN_ASIDE, 1.0, looks_in * looks_in);
        strength = max(strength, lamp.glow_around);
        gl_Position = onScreen(view, place * (1.0 - min(clamp(lamp.glow, BEFORE_LAMP, lamp.glow_around > 0.0 ? MOST_BEFORE_AROUND : MOST_BEFORE) / away, 0.5)));
        const vec2 size = max(vec2(view.zoom_x, view.zoom_y) * lamp.glow * mix(0.6, 1.0, strength), vec2(view.row_x, view.row_y) * LEAST_GLOW * gl_Position.w);
        gl_Position.xy += out_at * size;
        if (lamp.glow <= 0.0) {
            strength = 0.0;
        }
    } else {
        const int number = gl_VertexIndex - GLOW_CORNERS;
        const int band = number / (BEAM_SIDES * 6);
        const int corner = number % 6;
        const int step_out = corner == 1 || corner == 2 || corner == 4 ? 1 : 0;
        const int step_round = corner == 2 || corner == 4 || corner == 5 ? 1 : 0;
        const float along = float(band + step_out) / float(BEAM_BANDS) * lamp.beam_length;
        const float angle = float(number / 6 % BEAM_SIDES + step_round) / float(BEAM_SIDES) * 6.2831853;
        const float slope = min(sqrt(max(1.0 - lamp.edge * lamp.edge, 0.0)) / max(lamp.edge, 0.1), 3.0);
        const vec3 right = normalize(cross(to, abs(to.z) < 0.9 ? vec3(0.0, 0.0, 1.0) : vec3(1.0, 0.0, 0.0)));
        const vec3 out_from_middle = right * cos(angle) + cross(right, to) * sin(angle);
        gl_Position = onScreen(view, place + to * along + out_from_middle * (LAMP_RADIUS + along * slope * BEAM_WIDTH));
        const float left = 1.0 - float(band) / float(BEAM_BANDS);
        strength = lamp.beam * left * left;
    }
    const float fog = clamp(view.fog_full - view.fog_near / max(dot(place, toAhead(view)), 0.01), 0.0, 1.0);
    out_color = vec4(color, strength * (1.0 - fog));
    if (out_color.a <= 0.0) {
        gl_Position = vec4(0.0, 0.0, 0.0, 1.0);
    }
}
