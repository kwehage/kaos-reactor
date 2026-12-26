// Shared by the datamosh passes (see kaos/reactor/datamosh.h). Work-space passes run
// on the picture at the work resolution and address it in pixels.
layout(std140, binding = 0) uniform Datamosh {
    vec4 rect;     // the picture within the scene texture (uv)
    vec4 sizes;    // work width, height; blocks across, down
    vec4 frame;    // macroblock size (px), state (0 clean, 1 I-frame dropped, 2 P-frame held), time, frames this step
    vec4 mosh;     // vector gain, residual, intra threshold (mean abs luma), compression
    vec4 push;     // music field (px per frame), field time, seed, search range (px)
    vec4 reveal;   // progress (0 none -> 1 all), style, wipe direction
    vec4 extra;    // 1 = start over, glitch tick, pull centre (0-1)
    vec4 grid;     // motion texture size, top mip level, 1 = keep intra blocks
    vec4 cut;      // 1 = this frame is a cut (its keyframe is dropped), block jitter, accent shove (px)
} m;

const int STYLE_MELT   = 0;
const int STYLE_PULL   = 1;
const int STYLE_WIPE   = 2;
const int STYLE_BLOCKS = 3;
const int STYLE_GLITCH = 4;

float hash12(vec2 p) {
    uvec2 q = uvec2(ivec2(floor(p)) + 32768) * uvec2(1597334673u, 3812015801u);
    uint  n = (q.x ^ q.y) * 1597334673u;
    n ^= n >> 15u;
    return float(n * 2246822519u >> 8u) / 16777216.0;
}
float vnoise(vec2 p) {
    vec2 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash12(i), hash12(i + vec2(1, 0)), f.x),
               mix(hash12(i + vec2(0, 1)), hash12(i + vec2(1, 1)), f.x), f.y);
}
float fbm(vec2 p) {
    float s = 0.0, a = 0.5;
    for (int i = 0; i < 4; i++) {
        s += a * vnoise(p);
        p  = mat2(1.6, 1.2, -1.2, 1.6) * p + 17.3;
        a *= 0.5;
    }
    return s / 0.9375;
}

// BT.601 full range, as the codecs use.
vec3 to_ycc(vec3 c) {
    return vec3(dot(c, vec3(0.299, 0.587, 0.114)),
                dot(c, vec3(-0.168736, -0.331264, 0.5)),
                dot(c, vec3(0.5, -0.418688, -0.081312)));
}
vec3 to_rgb(vec3 y) {
    return vec3(y.x + 1.402 * y.z, y.x - 0.344136 * y.y - 0.714136 * y.z, y.x + 1.772 * y.y);
}
