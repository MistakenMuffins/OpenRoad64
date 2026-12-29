#version 460

const float STEPS = 6.0;
const float CORE = 0.22;   // of the radius: around the lamp itself
const float WHITE = 0.35;  // so much white is in that

layout(location = 0) flat in vec4 in_color;
layout(location = 1) in vec2 in_at;
layout(location = 2) flat in float in_radius;

layout(location = 0) out vec4 out_color;

// One block is a pixel of the N64.
void main() {
    const float from_middle = length(floor(in_at) + 0.5) / in_radius;
    const float left = max(1.0 - from_middle, 0.0);
    const float glow = ceil(left * sqrt(left) * STEPS - 0.25) / STEPS;
    out_color = vec4(mix(in_color.rgb, vec3(1.0), from_middle < CORE ? WHITE : 0.0), in_color.a * glow);
}
