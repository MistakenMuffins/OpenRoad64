#version 460

const float STEPS = 12.0;
const float MOST = 0.65;   // how strong it is in the middle
const float CORE = 0.15;   // of the radius: around the lamp itself
const float WHITE = 0.25;  // so much white is in that

layout(location = 0) flat in vec4 in_color;
layout(location = 1) in vec2 in_at;
layout(location = 2) flat in float in_radius;

layout(location = 0) out vec4 out_color;

// One block is a pixel of the N64.
void main() {
    const float from_middle = length(floor(in_at) + 0.5) / in_radius;
    const float left = max(1.0 - from_middle, 0.0);
    const float glow = MOST * floor(left * sqrt(left) * STEPS + 0.5) / STEPS;  // fades to nothing, or it would be a disc with a rim
    out_color = vec4(mix(in_color.rgb, vec3(1.0), from_middle < CORE ? WHITE : 0.0), in_color.a * glow);
}
