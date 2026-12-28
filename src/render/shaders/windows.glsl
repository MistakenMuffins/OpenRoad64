// The lit windows of buildings, and the square glow around them. Needs common.glsl; for fragment shaders.
// GpuView::windows is a list that Renderer::windowTable makes; what is in it stands there.

const float LIT = 0.4;               // so many of a building's windows
const float WINDOW_GLOW = 5.0;       // how far it goes, in the texture's pixels
const float WINDOW_STEPS = 4.0;      // of the glow
const float GLOW_BRIGHTNESS = 0.45;  // beside the window
const uint ALWAYS_LIT = 0u;          // as a seed

float chanceOf(uvec3 numbers) {
    uint mixed = numbers.x * 73856093u ^ numbers.y * 19349663u ^ numbers.z * 83492791u;
    mixed = (mixed ^ mixed >> 13) * 1274126177u;
    return float((mixed ^ mixed >> 16) & 0xFFFFu) / 65536.0;
}

// Mostly warm, some a cool white, and a few the blue of a TV.
vec3 windowColor(float chance) {
    return chance < 0.7 ? vec3(1.0, 0.83, 0.55) : chance < 0.9 ? vec3(0.89, 0.92, 1.0) : vec3(0.55, 0.71, 1.0);
}

// How much of a pixel of the screen lies between the two, across or down. `wide`: the pixel in the texture's.
vec2 partInside(vec2 at, vec2 wide, vec2 first, vec2 last) {
    return clamp((min(at + wide * 0.5, last) - max(at - wide * 0.5, first)) / wide, 0.0, 1.0);
}

// The colour of the light, and in alpha how much of the wall it takes the place of. `seed`: another building has other windows lit.
vec4 windowsAt(GpuView view, uint texture_number, vec2 uv, uint seed) {
    const vec2 wide_uv = fwidth(uv);
    if (texture_number >= view.window_count) {
        return vec4(0.0);
    }
    const uint first = view.windows.at[1u + texture_number];
    if (first == 0u) {
        return vec4(0.0);
    }
    const vec2 size = vec2(view.windows.at[first], view.windows.at[first + 1u]);
    const float reach = WINDOW_GLOW * uintBitsToFloat(view.windows.at[first + 2u]);
    const uint count = view.windows.at[first + 3u];
    const vec2 tile = floor(uv);
    const vec2 place = (uv - tile) * size;
    const vec2 wide = max(wide_uv * size, vec2(1.0));  // from far away several of the texture's pixels are one
    const vec2 at = vec2(wide.x > 1.0 ? place.x : floor(place.x) + 0.5, wide.y > 1.0 ? place.y : floor(place.y) + 0.5);
    vec4 light = vec4(0.0);
    vec3 glow = vec3(0.0);
    for (uint i = 0u; i < count; i++) {
        const uint from = view.windows.at[first + 4u + i * 2u], to = view.windows.at[first + 5u + i * 2u];
        const vec2 lowest = vec2(from & 0xFFFFu, from >> 16), highest = vec2(to & 0xFFFFu, to >> 16);
        const vec2 outside = max(max(lowest - at, at - highest), 0.0);
        const float away = max(outside.x, outside.y);  // square
        if (away > reach + max(wide.x, wide.y)) {
            continue;
        }
        const uvec3 numbers = uvec3(seed, uint(int(tile.x) & 255) * 256u + uint(int(tile.y) & 255), i);
        if (seed != ALWAYS_LIT && chanceOf(numbers) >= LIT) {
            continue;
        }
        const vec3 color = seed == ALWAYS_LIT ? windowColor(0.0) : windowColor(chanceOf(numbers.zxy + 7u));
        const vec2 inside = partInside(at, wide, lowest, highest);
        const float covered = inside.x * inside.y;
        light = max(light, vec4(color * covered, covered));
        const float left = reach > 0.0 ? ceil(clamp(1.0 - away / reach, 0.0, 1.0) * WINDOW_STEPS) / WINDOW_STEPS : 0.0;
        glow = max(glow, color * left * left * GLOW_BRIGHTNESS);
    }
    return vec4(max(light.rgb, glow * (1.0 - light.a)), light.a) * view.window_light;
}
