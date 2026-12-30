// What the lamps give a surface. Needs common.glsl, camera.glsl and one_lamp.glsl; for fragment shaders.
// Each pixel only asks the lamps of its tile.

const float GROUND = 0.5;            // how far it faces up at least; what is steeper is a wall
const ivec2 POOL_SQUARES = ivec2(4, 5);  // across and along the puddle

// `corner`: from 0 0 to POOL_SQUARES.
float poolAtCorner(vec2 corner) {
    const vec2 at = corner / vec2(POOL_SQUARES) * 2.0 - 1.0;
    const float left = max(1.0 - dot(at, at), 0.0);
    return left * left;
}

// The brightness of the grid's three corners around the place, mixed as in a triangle of the N64. `at`: from -1 to 1.
float poolAt(vec2 at) {
    const vec2 place = (at + 1.0) / 2.0 * vec2(POOL_SQUARES);
    const vec2 corner = min(floor(place), vec2(POOL_SQUARES) - 1.0);
    const vec2 part = place - corner;
    const float first = poolAtCorner(corner), last = poolAtCorner(corner + 1.0);
    if (part.x > part.y) {
        const float right = poolAtCorner(corner + vec2(1.0, 0.0));
        return first + (right - first) * part.x + (last - right) * part.y;
    }
    const float ahead = poolAtCorner(corner + vec2(0.0, 1.0));
    return first + (last - ahead) * part.x + (ahead - first) * part.y;
}

// Where in lamp_tiles this pixel's tile starts.
uint lampTile(GpuView view) {
    const vec2 at = (gl_FragCoord.xy - vec2(view.tiles_left, view.tiles_top)) * vec2(view.tiles_x, view.tiles_y);
    const uvec2 tile = min(uvec2(max(at, vec2(0.0))), uvec2(LAMP_TILES_ACROSS, LAMP_TILES_DOWN) - 1u);
    return (tile.y * LAMP_TILES_ACROSS + tile.x) * LAMP_TILE_NUMBERS;
}

vec3 toLamp(GpuView view, GpuLight lamp, vec3 place) {
    return lampPlace(view, lamp) - place;
}

// How much of the lamp's light gets to `place`, from the camera, past what stands before it. `apart`: nothing that is nearer to
// the place than so many metres counts, so that a thing doesn't lie in its own shadow. As with the sun nothing smooths the edges.
float lampReaches(GpuView view, GpuLight lamp, vec3 place, float apart) {
    if (lamp.shadow <= 0.0) {
        return 1.0;
    }
    GpuView from = Views(uvec2(lamp.shadow_view_low, lamp.shadow_view_high)).view;
    const vec3 from_lamp = -toLamp(view, lamp, place);
    const float away = max(length(from_lamp), 0.01);
    const vec4 at = onScreen(from, from_lamp * max(1.0 - apart / away, 0.1));
    if (at.w <= from.near_limit || max(abs(at.x), abs(at.y)) >= at.w) {
        return 1.0;
    }
    const int size = textureSize(pictures[nonuniformEXT(view.lamp_map)], 0).x / int(LAMP_MAPS_ACROSS);
    const ivec2 tile = ivec2(lamp.shadow_tile % LAMP_MAPS_ACROSS, lamp.shadow_tile / LAMP_MAPS_ACROSS);
    const ivec2 pixel = tile * size + min(ivec2((at.xy / at.w * 0.5 + 0.5) * float(size)), size - 1);
    const float nearest = texelFetch(pictures[nonuniformEXT(view.lamp_map)], ivec3(pixel, 0), 0).r;
    return nearest > at.z / at.w ? 1.0 - lamp.shadow : 1.0;
}

// What one lamp's puddle gives the ground at `place`, from the camera.
vec3 poolOf(GpuView view, GpuLight lamp, vec3 place) {
    const float NEARLY_LEVEL = 0.01;  // such a ray never meets the floor
    const vec3 from_lamp = -toLamp(view, lamp, place);
    const vec3 along = vec3(lamp.pool_along_x, lamp.pool_along_y, lamp.pool_along_z);
    const vec3 up = vec3(lamp.pool_up_x, lamp.pool_up_y, lamp.pool_up_z);
    const float below = -dot(from_lamp, up);
    if (below < NEARLY_LEVEL) {
        return vec3(0.0);
    }
    const float to_floor = lamp.pool_height / below;  // 1: the ground is as far as the floor
    const vec3 on_floor = from_lamp * to_floor;
    const vec2 at = vec2(dot(on_floor, cross(along, up)) / lamp.pool_half_width, (dot(on_floor, along) - lamp.pool_ahead) / lamp.pool_half_length);
    if (max(abs(at.x), abs(at.y)) >= 1.0) {
        return vec3(0.0);
    }
    const float left = min(to_floor, 1.0) * smoothstep(1.0 / POOL_DEEPEST, 2.0 / POOL_DEEPEST, to_floor);
    return unpackUnorm4x8(lamp.color).rgb * lamp.pool * poolAt(at) * left * left;
}

// The puddles of light on the ground, to add to its colour. Each is cast from its lamp: the picture lies on a flat floor
// under the thing, and the ground gets what the ray from the lamp through it meets there. So it bends over hills, and is weaker
// where the ground is further away than that floor, down to nothing.
vec3 poolsAt(GpuView view, vec3 place) {
    const float APART = 0.15;
    vec3 sum = vec3(0.0);
    const uint tile = lampTile(view) + LAMP_TILE_PART;
    for (uint i = 0u; i < LAMP_TILE_PART; i++) {
        for (uint lamps = view.lamp_tiles.at[tile + i]; lamps != 0u; lamps &= lamps - 1u) {
            GpuLight lamp = view.lights.at[i * 32u + uint(findLSB(lamps))];
            const vec3 pool = poolOf(view, lamp, place);
            sum += pool != vec3(0.0) ? pool * lampReaches(view, lamp, place, APART) : pool;
        }
    }
    return sum;
}

vec3 lampOn(GpuView view, GpuLight lamp, vec3 place, vec3 normal) {
    const vec3 to_lamp = toLamp(view, lamp, place);
    const float distance_sq = dot(to_lamp, to_lamp);
    if (distance_sq >= lamp.reach * lamp.reach) {
        return vec3(0.0);
    }
    const float away = max(sqrt(distance_sq), 0.01);
    const float middle = -dot(to_lamp, vec3(lamp.to_x, lamp.to_y, lamp.to_z)) / away;
    if (middle <= lamp.edge) {
        return vec3(0.0);
    }
    const float left = 1.0 - away / lamp.reach;
    const float faces = max(dot(normal, to_lamp) / away, 0.0);
    return unpackUnorm4x8(lamp.color).rgb * lamp.brightness * partInCone(lamp, middle) * left * faces;
}

// Many lamps together: up to `most` in the brightest colour, and the nearer to that the less each adds.
vec3 capLight(vec3 light, float most) {
    const float strongest = max(max(light.r, light.g), light.b);
    return strongest > 0.0 ? light * (most * (1.0 - exp(-strongest / most)) / strongest) : light;
}

// The light on everything but the ground. `apart`: see lampReaches().
vec3 lampsAt(GpuView view, vec3 place, vec3 normal, float apart) {
    vec3 sum = vec3(0.0);
    const uint tile = lampTile(view);
    for (uint i = 0u; i < LAMP_TILE_PART; i++) {
        for (uint lamps = view.lamp_tiles.at[tile + i]; lamps != 0u; lamps &= lamps - 1u) {
            GpuLight lamp = view.lights.at[i * 32u + uint(findLSB(lamps))];
            const vec3 light = lampOn(view, lamp, place, normal);
            sum += light != vec3(0.0) ? light * lampReaches(view, lamp, place, apart) : light;
        }
    }
    return sum;
}
