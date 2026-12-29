#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"

// The second step: the light of each window goes a few of the N64's pixels around it. Only within its own view.
const int REACH = 5;
const float BRIGHTNESS = 8.0;
const float MOST = 0.5;  // where there are many windows, so that a skyline doesn't become one blob

layout(location = 0) out vec4 out_color;

void main() {
    GpuView view = draw.view.view;
    const ivec2 size = textureSize(pictures[draw.texture], 0).xy;
    const vec2 to_small = vec2(size) / textureSize(pictures[draw.whole_picture], 0).xy;
    const ivec2 first = ivec2(floor(vec2(view.picture_left, view.picture_top) * to_small));
    const ivec2 last = min(ivec2(ceil(vec2(view.picture_left + view.picture_width, view.picture_top + view.picture_height) * to_small)), size) - 1;
    vec3 sum = vec3(0.0);
    float weights = 0.0;
    for (int y = -REACH; y <= REACH; y++) {
        for (int x = -REACH; x <= REACH; x++) {
            const float left = max(1.0 - length(vec2(x, y)) / (float(REACH) + 0.5), 0.0);
            const ivec2 at = ivec2(gl_FragCoord.xy) + ivec2(x, y);
            weights += left * left;
            if (left > 0.0 && all(greaterThanEqual(at, first)) && all(lessThanEqual(at, last))) {
                sum += texelFetch(pictures[draw.texture], ivec3(at, 0), 0).rgb * left * left;
            }
        }
    }
    const vec3 light = sum / weights * BRIGHTNESS;
    out_color = vec4(light / (1.0 + max(light.r, max(light.g, light.b)) / MOST), 1.0);
}
