// Reads textures as the player wants them. Needs common.glsl; for fragment shaders.

int wrapPixel(int at, int size, bool repeats) {
    return repeats ? at - size * int(floor(float(at) / float(size))) : clamp(at, 0, size - 1);
}

vec4 pixelAt(uint id, GpuTexture info, ivec2 at, int layer) {
    const bool repeats = (info.flags & TEXTURE_REPEATS) != 0u;
    const ivec2 inside = ivec2(wrapPixel(at.x, int(info.width), repeats), wrapPixel(at.y, int(info.height), repeats));
    return texelFetch(pictures[nonuniformEXT(id)], ivec3(inside, layer), 0);
}

// The N64 mixes only three pixels: the square of four around the point is cut into two triangles.
// Its cut goes from the upper right to the lower left, but nearly all pictures are upside down in the
// ROM and were turned round for us, and their cuts with them: from the upper left to the lower right.
vec4 readLikeN64(uint id, GpuTexture info, vec2 uv, int layer) {
    const vec2 at = uv * vec2(info.width, info.height) - 0.5;
    const ivec2 corner = ivec2(floor(at));
    const vec2 part = at - floor(at);
    const vec4 upper_left = pixelAt(id, info, corner, layer);
    const vec4 lower_right = pixelAt(id, info, corner + ivec2(1, 1), layer);
    if (part.x <= part.y) {
        const vec4 lower_left = pixelAt(id, info, corner + ivec2(0, 1), layer);
        return lower_left + part.x * (lower_right - lower_left) + (1.0 - part.y) * (upper_left - lower_left);
    }
    const vec4 upper_right = pixelAt(id, info, corner + ivec2(1, 0), layer);
    return upper_right + (1.0 - part.x) * (upper_left - upper_right) + part.y * (lower_right - upper_right);
}

// `across` and `down`: how much uv changes to the next pixel of the screen.
vec4 readTextureStep(Textures textures, uint id, vec2 uv, vec2 across, vec2 down, uint time_ms, uint texture_filter,
                     bool smooth_distance) {
    const GpuTexture info = textures.at[id];
    const bool is_dark = (time_ms & DARK_BLINKERS) != 0u && info.dark_frame != 0u;
    const int layer = is_dark ? int(info.dark_frame) : info.frame_count > 1u ? int((time_ms & ~DARK_BLINKERS) / info.frame_ms % info.frame_count) : 0;

    const vec2 size = vec2(info.width, info.height);
    const vec2 step_x = across * size;
    const vec2 step_y = down * size;
    // Above 0: several of the texture's pixels fall on one of the screen's.
    const float shrunk = 0.5 * log2(max(max(dot(step_x, step_x), dot(step_y, step_y)), 1e-12));

    uint which = (info.flags & TEXTURE_REPEATS) != 0u ? SAMPLER_REPEATS : 0u;
    if (smooth_distance) {
        which |= SAMPLER_MIPS;
    }
    if (texture_filter != FILTER_SHARP || (smooth_distance && shrunk > 0.0)) {
        which |= SAMPLER_SMOOTH;
    }
    if (texture_filter != FILTER_N64 || (smooth_distance && shrunk >= 1.0)) {
        return textureGrad(nonuniformEXT(sampler2DArray(pictures[nonuniformEXT(id)], samplers[nonuniformEXT(which)])),
                           vec3(uv, layer), across, down);
    }
    const vec4 like_n64 = readLikeN64(id, info, uv, layer);
    if (!smooth_distance || shrunk <= 0.0) {
        return like_n64;
    }
    const vec4 from_far = textureGrad(nonuniformEXT(sampler2DArray(pictures[nonuniformEXT(id)], samplers[nonuniformEXT(which)])),
                                      vec3(uv, layer), across, down);
    return mix(like_n64, from_far, shrunk);
}

vec4 readTexture(Textures textures, uint id, vec2 uv, uint time_ms, uint texture_filter, bool smooth_distance) {
    return readTextureStep(textures, id, uv, dFdx(uv), dFdy(uv), time_ms, texture_filter, smooth_distance);
}

vec4 colorPicture(vec4 texel, vec4 color, vec4 second_color, uint colors) {
    if (colors == COLORS_TWO) {
        return vec4(mix(second_color.rgb, color.rgb, texel.rgb), texel.a * color.a);
    }
    if (colors == COLORS_SHAPE) {
        return vec4(color.rgb, texel.a * color.a);
    }
    return texel * color;
}
