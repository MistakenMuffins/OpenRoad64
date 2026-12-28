// What the weather needs of chance, in blocks. Needs common.glsl; for fragment shaders.

// Any mix of the two numbers that looks like chance.
uint mixedAt(ivec2 cell) {
    uint mixed = uint(cell.x) * 1597334677u ^ uint(cell.y) * 3812015801u;
    mixed = (mixed ^ mixed >> 15) * 2246822519u;
    return mixed ^ mixed >> 13;
}

// From 0 to 1.
float chanceFrom(uint mixed) { return float(mixed & 0xFFFFFu) / float(0xFFFFFu); }
float chanceAt(ivec2 cell) { return chanceFrom(mixedAt(cell)); }

// The same in one direction and with sharp bends, for lightning.
float zigzag(float at, int kind) {
    const int cell = int(floor(at));
    return mix(chanceAt(ivec2(cell, kind)), chanceAt(ivec2(cell + 1, kind)), fract(at));
}

// Goes smoothly from one whole number to the next.
float hills(vec2 at) {
    const ivec2 cell = ivec2(floor(at));
    const vec2 part = smoothstep(0.0, 1.0, fract(at));
    return mix(mix(chanceAt(cell), chanceAt(cell + ivec2(1, 0)), part.x), mix(chanceAt(cell + ivec2(0, 1)), chanceAt(cell + ivec2(1, 1)), part.x), part.y);
}
