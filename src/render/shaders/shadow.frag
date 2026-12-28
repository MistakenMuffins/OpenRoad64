#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
#include "texture.glsl"

// The shadow map only has depth. Holes let the sun through.
layout(constant_id = 1) const int ALPHA_USE = 0;
const float EDGE = 0.5;

layout(location = 0) in vec2 in_uv;
layout(location = 3) flat in uint in_texture;
layout(location = 6) flat in uint in_time_ms;

void main() {
    GpuView view = draw.view.view;
    if (ALPHA_USE != 0 && readTexture(view.textures, in_texture, in_uv, in_time_ms, FILTER_SMOOTH, false).a < EDGE) {
        discard;
    }
}
