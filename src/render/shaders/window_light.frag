#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"

// The first step of the glow of lit windows far away: a picture as small as that of the N64, with only their light. The alpha of
// the views says how much of a pixel that is, see model.frag. Each of its pixels has the mean, so nothing flickers.
const int SAMPLES = 4;  // across and down in each: every one is the mean of four pixels

layout(location = 0) in vec2 in_uv;

layout(location = 0) out vec4 out_color;

void main() {
    const vec2 wide = fwidth(in_uv);
    vec3 sum = vec3(0.0);
    for (int i = 0; i < SAMPLES * SAMPLES; i++) {
        const vec2 at = in_uv + ((vec2(i % SAMPLES, i / SAMPLES) + 0.5) / float(SAMPLES) - 0.5) * wide;
        const vec4 color = textureLod(sampler2DArray(pictures[draw.texture], samplers[SAMPLER_SMOOTH]), vec3(at, 0.0), 0.0);
        sum += color.rgb * color.a;
    }
    out_color = vec4(sum / float(SAMPLES * SAMPLES), 1.0);
}
