#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
#include "camera.glsl"

// The halo of a lamp far away. It lies on the finished picture, as large as it is and whole, if the lamp itself is seen: the
// ground right below a lamp would else cut off half of it.
const int SAMPLES = 3;          // across and down, around the lamp
const float SAMPLE_STEP = 0.7;  // of the N64's pixels
const float SEEN = 0.5;         // of the samples: then it is as bright as it gets

layout(location = 0) flat out vec4 out_color;
layout(location = 1) out vec2 out_at;  // in the N64's pixels from the middle
layout(location = 2) flat out float out_radius;

// How much of the lamp nothing hides. In steps between the samples, so that it doesn't go out at once behind a pole.
float seenPart(GpuView view, vec2 middle, float nearer) {
    const vec2 size = vec2(view.picture_width, view.picture_height);
    float seen = 0.0;
    for (int i = 0; i < SAMPLES * SAMPLES; i++) {
        const vec2 step = (vec2(i % SAMPLES, i / SAMPLES) - float(SAMPLES / 2)) * SAMPLE_STEP;
        const vec2 part = clamp((middle + step * vec2(view.row_x, view.row_y)) * 0.5 + 0.5, 0.0, 1.0);
        const ivec2 pixel = ivec2(view.picture_left, view.picture_top) + ivec2(min(part * size, size - 1.0));
        seen += texelFetch(pictures[nonuniformEXT(view.depth_picture)], ivec3(pixel, 0), 0).r <= view.near_limit / nearer ? 1.0 : 0.0;
    }
    return min(seen / (float(SAMPLES * SAMPLES) * SEEN), 1.0);
}

void main() {
    GpuView view = draw.view.view;
    const GpuHalo halo = view.halos.at[gl_InstanceIndex];
    const vec4 place = onScreen(view, fromCamera(view, ivec3(halo.cell_x, halo.cell_y, halo.cell_z), vec3(halo.x, halo.y, halo.z)));
    const vec2 middle = place.xy / place.w;
    const int corner = gl_VertexIndex < 3 ? gl_VertexIndex : gl_VertexIndex - 2;  // 0 1 2, 1 2 3
    out_radius = halo.radius;
    out_at = (vec2(corner & 1, corner >> 1) * 2.0 - 1.0) * halo.radius;
    out_color = vec4(unpackUnorm4x8(halo.color).rgb, halo.strength * seenPart(view, middle, place.w - halo.nearer));
    gl_Position = out_color.a > 0.0 ? vec4(middle + out_at * vec2(view.row_x, view.row_y), 0.0, 1.0) : vec4(0.0, 0.0, 0.0, 1.0);
}
