#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"

// The last step: that is added to the finished views. One block is a pixel of the N64.
layout(location = 0) in vec2 in_uv;

layout(location = 0) out vec4 out_color;

void main() {
    out_color = vec4(textureLod(sampler2DArray(pictures[draw.texture], samplers[0]), vec3(in_uv, 0.0), 0.0).rgb, 1.0);
}
