#version 460

const float BLOCKS = 6.0;  // in half of the glow
const float STEPS = 5.0;
const float CORE = 0.3;    // of the glow: the lamp itself
const float WHITE = 0.6;   // so much white is in that. None in a glow without a lamp: there the colour counts

layout(location = 0) flat in vec4 in_color;
layout(location = 1) in vec2 in_at;
layout(location = 2) flat in uint in_is_glow;

layout(location = 0) out vec4 out_color;

void main() {
    out_color = in_color;
    if (in_is_glow != 0u) {
        const float from_middle = length((floor(in_at * BLOCKS) + 0.5) / BLOCKS);
        const float glow = ceil(max(1.0 - from_middle, 0.0) * STEPS) / STEPS;
        out_color = from_middle < CORE ? vec4(mix(in_color.rgb, vec3(1.0), in_is_glow == 2u ? 0.0 : WHITE), min(in_color.a * 2.0, 1.0)) : vec4(in_color.rgb, in_color.a * glow * glow);
    }
}
