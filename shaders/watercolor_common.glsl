layout(std140, binding = 0) uniform Watercolor {
    vec4 rect;       // the picture within the source texture
    vec4 frame;      // aspect, dt, time, 1 = start over
    vec4 paint;      // wetness, follow, coverage, brush (uv of picture height)
    vec4 look;       // edges, paper, pigment, swell push
    vec4 sizes;      // paint texture size, output size
    vec4 extra;      // bloom colour strength
    vec4 drops[8];   // x, y (picture heights), radius, strength
    vec4 inks[8];    // uv the drop takes its colour from, 1 = coloured, 0 = clean water
} w;

float hash(vec2 p) {
    uvec2 q = uvec2(ivec2(floor(p))) * uvec2(1597334673u, 3812015801u);
    uint  n = (q.x ^ q.y) * 1597334673u;
    n ^= n >> 15u;
    return float(n * 2246822519u >> 8u) / 16777216.0;
}
float noise(vec2 p) {
    vec2 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash(p), hash(p + vec2(1, 0)), f.x),
               mix(hash(p + vec2(0, 1)), hash(p + vec2(1, 1)), f.x), f.y);
}
float fbm(vec2 p) {
    float s = 0.0, a = 0.5;
    for (int i = 0; i < 4; i++) {
        s += a * noise(p);
        p  = mat2(1.6, 1.2, -1.2, 1.6) * p + 17.3;
        a *= 0.5;
    }
    return s / 0.9375;
}
