#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
#include "camera.glsl"

// Rain and snow. All of it is in a box around the camera and comes in again on the other side, so nothing has to be kept:
// each drop is only a number.
const float BOX = 32.0;        // metres; CELL_SIZE is a multiple of it
const float SEEN_SECONDS = 0.03;  // a drop is as long as its way in that time, as on a photograph
const float MOST_LENGTH = 1.2;
const float DROP_WIDTH = 0.7;  // of the N64's pixels
const float FLAKE = 0.045;     // half its size, in metres
const float FLAKE_LEAST = 0.6;  // in the N64's pixels
const float SWAY = 0.35;       // metres
const vec3 RAIN = vec3(0.80, 0.87, 1.0);
const vec3 SNOW = vec3(1.0, 1.0, 1.0);

layout(location = 0) out vec4 out_color;

// Three numbers from 0 to 1 that look like chance.
vec3 chanceOf(uint number) {
    uvec3 mixed = uvec3(number * 1597334677u, number * 3812015801u, number * 2798796415u) + uvec3(17u, 9173u, 60493u);
    mixed = (mixed ^ mixed >> 15) * 2246822519u;
    mixed = (mixed ^ mixed >> 13) * 3266489917u;
    return vec3((mixed ^ mixed >> 16) & 0xFFFFFu) / float(0x100000u);
}

void main() {
    GpuView view = draw.view.view;
    const bool is_rain = gl_InstanceIndex < int(view.rain_count);
    const vec3 chance = chanceOf(uint(gl_InstanceIndex));
    const vec3 moved = is_rain ? vec3(view.rain_moved_x, view.rain_moved_y, view.rain_moved_z) : vec3(view.snow_moved_x, view.snow_moved_y, view.snow_moved_z);
    const vec3 before_eye = toAhead(view) * BOX * 0.4;
    const vec3 eye = vec3(view.eye_x, view.eye_y, view.eye_z);
    // Fixed in the world, but for its own fall: the camera only chooses which of the boxes, all alike, is seen. At the box's
    // sides a drop comes and goes unseen, or they would flash up in turns.
    const vec3 in_box = fract(chance + (moved - eye - before_eye) / BOX) - 0.5;
    const float to_side = max(abs(in_box.x), max(abs(in_box.y), abs(in_box.z))) * 2.0;
    vec3 place = in_box * BOX + before_eye;

    vec3 way = vec3(0.0);
    if (is_rain) {
        way = vec3(view.rain_way_x, view.rain_way_y, view.rain_way_z) * SEEN_SECONDS;
        way *= min(1.0, MOST_LENGTH / max(length(way), 1e-4));
    } else {
        const float at = float(view.time_ms % 6283000u) * 0.001 * (1.0 + floor(chance.x * 3.0)) + chance.y * 6.283;
        place.xy += vec2(sin(at), cos(at)) * SWAY;
    }

    const int corner = gl_VertexIndex < 3 ? gl_VertexIndex : gl_VertexIndex - 2;  // 0 1 2, 1 2 3
    const vec2 side = vec2(corner & 1, corner >> 1) * 2.0 - 1.0;
    const vec4 from = onScreen(view, place);
    const vec4 to = onScreen(view, place - way);
    const float far = clamp(length(place) / (BOX * 0.9), 0.0, 1.0);
    out_color = vec4((is_rain ? RAIN : SNOW) * unpackUnorm4x8(view.falling_color).rgb, (is_rain ? 0.55 : 0.95) * (1.0 - far * far) * (1.0 - smoothstep(0.75, 1.0, to_side)));
    if (from.w < 0.5 || to.w < 0.5) {
        gl_Position = vec4(0.0, 0.0, 0.0, 1.0);  // behind the camera, or right in front of it
        return;
    }
    const vec2 pixel = vec2(view.row_x, view.row_y);
    if (is_rain) {
        const vec2 along = (to.xy / to.w - from.xy / from.w) / pixel;
        const vec2 across = length(along) > 0.01 ? normalize(vec2(-along.y, along.x)) : vec2(1.0, 0.0);
        gl_Position = side.y < 0.0 ? from : to;
        gl_Position.xy += across * side.x * DROP_WIDTH * 0.5 * pixel * gl_Position.w;
    } else {
        gl_Position = from;
        gl_Position.xy += side * max(vec2(view.zoom_x, view.zoom_y) * FLAKE, pixel * FLAKE_LEAST * from.w);
    }
}
