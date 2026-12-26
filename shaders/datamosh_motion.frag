#version 450
#extension GL_GOOGLE_include_directive : require
layout(location = 0) out vec4 out_color;   // rg = motion vector (px), b = match error, a = 1 intra block
#include "datamosh_common.glsl"
layout(binding = 1) uniform sampler2D u_cur;    // this source frame
layout(binding = 2) uniform sampler2D u_prev;   // the previous source frame (reference)
layout(binding = 3) uniform sampler2D u_last;   // last frame's vectors (predictors)

// Block-matching motion estimation, one fragment per macroblock, like a P-frame
// encoder: predictors from the last frame's field, then a three-step search on luma
// and a half-pel refinement. Each vector points from the block to the part of the
// previous frame it is predicted from.

float B;
vec2  origin;
int   n;      // samples across the block
float step_;

float block_sad(vec2 d) {
    vec2  inv = 1.0 / m.sizes.xy;
    float s = 0.0;
    for (int j = 0; j < n; j++) {
        for (int i = 0; i < n; i++) {
            vec2 p = origin + (vec2(i, j) + 0.5) * step_;
            float c = textureLod(u_cur, p * inv, 0.0).a;
            float r = textureLod(u_prev, (p + d) * inv, 0.0).a;
            s += abs(c - r);
        }
    }
    // Long vectors cost bits: a small bias keeps flat areas still, as encoders do.
    return s / float(n * n) + 0.0006 * length(d) / B;
}

void main() {
    ivec2 idx = ivec2(gl_FragCoord.xy);
    if (float(idx.x) >= m.sizes.z || float(idx.y) >= m.sizes.w) { out_color = vec4(0.0); return; }
    B      = m.frame.x;
    origin = vec2(idx) * B;
    n      = int(min(B, 8.0));
    step_  = B / float(n);

    vec2  best = vec2(0.0);
    float cost = block_sad(best);
    float zero = cost;
    // Predictors: this block and its neighbours in the last field.
    const ivec2 nb[5] = ivec2[](ivec2(0, 0), ivec2(-1, 0), ivec2(1, 0), ivec2(0, -1), ivec2(0, 1));
    for (int k = 0; k < 5; k++) {
        ivec2 q = clamp(idx + nb[k], ivec2(0), ivec2(m.sizes.zw) - 1);
        vec2  d = round(texelFetch(u_last, q, 0).rg);
        if (d == best) continue;
        float c = block_sad(d);
        if (c < cost) { cost = c; best = d; }
    }
    // Three-step search around the best predictor.
    float range = m.push.w;
    for (float s = exp2(floor(log2(max(range, 1.0)))) * 0.5; s >= 1.0; s *= 0.5) {
        vec2 centre = best;
        for (int k = 0; k < 9; k++) {
            if (k == 4) continue;
            vec2 d = centre + vec2(k % 3 - 1, k / 3 - 1) * s;
            if (any(greaterThan(abs(d), vec2(range)))) continue;
            float c = block_sad(d);
            if (c < cost) { cost = c; best = d; }
        }
    }
    // Half-pel refinement (bilinear, where H.264 uses a 6-tap filter).
    vec2 centre = best;
    for (int k = 0; k < 9; k++) {
        if (k == 4) continue;
        vec2  d = centre + vec2(k % 3 - 1, k / 3 - 1) * 0.5;
        float c = block_sad(d);
        if (c < cost) { cost = c; best = d; }
    }
    // Skip block: nearly as good as standing still.
    if (zero <= cost + 0.002) { best = vec2(0.0); cost = zero; }
    float intra = cost > m.mosh.z ? 1.0 : 0.0;
    out_color = vec4(best, cost, intra);
}
