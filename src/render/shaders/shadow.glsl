// Whether the sun reaches a place. Needs common.glsl.

const float FADE_START = 0.85;  // towards the map's edge its shadows fade out

// `at`: x and y from -1 to 1 across the map, and the depth. 1: in the sun, 0: in the shadow. Each pixel of the map is
// one square block of shadow; nothing smooths their edges.
float sunReaches(uint map, vec3 at) {
    const float to_edge = max(abs(at.x), abs(at.y));
    if (to_edge >= 1.0) {
        return 1.0;
    }
    const ivec2 size = textureSize(pictures[nonuniformEXT(map)], 0).xy;
    const ivec2 pixel = ivec2((at.xy * 0.5 + 0.5) * vec2(size));
    const float nearest = texelFetch(pictures[nonuniformEXT(map)], ivec3(pixel, 0), 0).r;
    return nearest > at.z ? smoothstep(FADE_START, 1.0, to_edge) : 1.0;
}
