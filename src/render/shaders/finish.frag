#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"

layout(location = 0) in vec2 in_uv;

layout(location = 0) out vec4 out_color;

// Brings the finished views to the window's size.
void main() {
    const uint which = draw.smooth_picture != 0u ? SAMPLER_SMOOTH : 0u;
    out_color = vec4(texture(sampler2DArray(pictures[draw.texture], samplers[which]), vec3(in_uv, 0.0)).rgb, 1.0);
}
