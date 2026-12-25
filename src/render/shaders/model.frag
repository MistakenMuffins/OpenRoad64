#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
#include "texture.glsl"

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
layout(location = 4) in vec3 in_normal;
layout(location = 5) flat in vec2 in_fog;
layout(location = 6) flat in uint in_time_ms;

layout(location = 0) out vec4 out_color;

void main() {
    GpuView view = draw.view.view;
    const vec4 texel = readTexture(view.textures, in_texture, in_uv, in_time_ms, view.texture_filter, view.smooth_distance != 0u);

    // The original's formula. It has no lamps: the light is the colour of the ground, or for the
    // ground itself that of its corners. Lighting with in_normal would go here.
    vec4 color = texel * in_light + in_glow;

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
    color.rgb = mix(min(color.rgb, 1.0) * unpackUnorm4x8(view.tint).rgb, unpackUnorm4x8(view.fog_color).rgb, fog);
    out_color = color;
}
