#version 450
#extension GL_GOOGLE_include_directive : require
layout(location = 0) out vec4 out_color;
#include "datamosh_common.glsl"
layout(binding = 1) uniform sampler2D u_dec;    // the last decoded frame (the reference)
layout(binding = 2) uniform sampler2D u_cur;    // the frame the P-frame was coded from
layout(binding = 3) uniform sampler2D u_prev;   // ... and the frame it was predicted from
layout(binding = 4) uniform sampler2D u_vec;    // that P-frame's vectors
layout(binding = 5) uniform sampler2D u_src;    // the picture now
layout(binding = 6) uniform sampler2D u_live;   // this frame's vectors, with mips

// Decodes one frame as a decoder that lost its keyframe would: every macroblock is
// copied from the last decoded picture, displaced by its motion vector, and the coded
// residual (the source difference, quantised: luma per 4x4 block, chroma per 8x8) is
// added on top. Intra blocks are coded fresh from the source.

vec2 size;
float B;

float q_step() { return m.mosh.w * 0.16; }

vec3 fetch_ycc(sampler2D t, ivec2 p) {
    return to_ycc(texelFetch(t, clamp(p, ivec2(0), ivec2(size) - 1), 0).rgb);
}

// The source as an intra block at this compression: the 4x4 DC plus quantised detail
// in luma, and chroma averaged over 2x2 (4:2:0) up to 8x8 blocks.
vec3 compressed(sampler2D t, ivec2 p) {
    vec3  here = fetch_ycc(t, p);
    float q    = q_step();
    if (q <= 0.0) return here;
    ivec2 b4 = (p / 4) * 4;
    float dc = 0.0;
    for (int j = 0; j < 4; j++)
        for (int i = 0; i < 4; i++) dc += fetch_ycc(t, b4 + ivec2(i, j)).x;
    dc /= 16.0;
    ivec2 b8 = (p / 8) * 8;
    vec2  ch = vec2(0.0);
    for (int j = 0; j < 4; j++)
        for (int i = 0; i < 4; i++) ch += fetch_ycc(t, b8 + ivec2(i, j) * 2).yz;
    ch /= 16.0;
    ivec2 b2 = (p / 2) * 2;
    vec2 ch2 = (fetch_ycc(t, b2).yz + fetch_ycc(t, b2 + ivec2(1, 0)).yz +
                fetch_ycc(t, b2 + ivec2(0, 1)).yz + fetch_ycc(t, b2 + ivec2(1, 1)).yz) * 0.25;
    float y = dc + round((here.x - dc) / q) * q;
    return vec3(y, mix(ch2, ch, m.mosh.w));
}

// The coded residual of this pixel's block: what the encoder adds to the motion
// compensated prediction to reach the source.
vec3 residual(ivec2 p, vec2 mv) {
    vec2 inv = 1.0 / size;
    ivec2 b4 = (p / 4) * 4;
    float dc = 0.0;
    for (int j = 0; j < 4; j++) {
        for (int i = 0; i < 4; i++) {
            ivec2 x = b4 + ivec2(i, j);
            dc += fetch_ycc(u_cur, x).x - to_ycc(textureLod(u_prev, (vec2(x) + 0.5 + mv) * inv, 0.0).rgb).x;
        }
    }
    dc /= 16.0;
    ivec2 b8 = (p / 8) * 8;
    vec2  ch = vec2(0.0);
    for (int j = 0; j < 4; j++) {
        for (int i = 0; i < 4; i++) {
            ivec2 x = b8 + ivec2(i, j) * 2;
            ch += fetch_ycc(u_cur, x).yz - to_ycc(textureLod(u_prev, (vec2(x) + 0.5 + mv) * inv, 0.0).rgb).yz;
        }
    }
    ch /= 16.0;
    float here = fetch_ycc(u_cur, p).x - to_ycc(textureLod(u_prev, (vec2(p) + 0.5 + mv) * inv, 0.0).rgb).x;
    float q    = max(q_step(), 1e-4);
    float y    = round(dc / (q * 0.5)) * (q * 0.5) + round((here - dc) / q) * q;
    return vec3(y, round(ch / (q * 0.5)) * (q * 0.5));
}

float aspect() { return size.x / size.y; }

// The music's own vector field, one vector per macroblock: curling flow pushed by the
// swell, which moves a still picture the way the next shot's motion would.
vec2 field(ivec2 idx) {
    vec2  c = (vec2(idx) + 0.5) * B / size.y;     // picture heights
    vec2  q = c * 1.7 + vec2(m.push.z * 13.1, m.push.z * 7.7) + vec2(m.push.y * 0.11, -m.push.y * 0.07);
    float e = 0.05;
    float dx = fbm(q + vec2(e, 0)) - fbm(q - vec2(e, 0));
    float dy = fbm(q + vec2(0, e)) - fbm(q - vec2(0, e));
    vec2  v  = vec2(dy, -dx) / (2.0 * e);
    vec2  f  = v / (0.6 + length(v)) * m.push.x;
    // Blocks don't agree with their neighbours, which is what tears the picture into blocks.
    vec2  k  = vec2(idx) + floor(m.push.y * 2.0) * 7.31;
    f += (vec2(hash12(k), hash12(k + 51.7)) - 0.5) * m.push.x * m.cut.y;
    // The accent's shove, a little uneven from block to block so the picture tears.
    f += m.cut.zw * (0.55 + 0.9 * hash12(vec2(idx) * 1.91 + 7.0));
    if (int(m.reveal.y) == STYLE_PULL) {
        vec2 o = c - m.extra.zw * vec2(aspect(), 1.0);
        f = f * 0.5 + o / max(length(o), 1e-3) * m.push.x * (1.0 + 2.5 * m.reveal.x);
    }
    return f;
}

// Order in which the macroblocks of the new picture arrive during a transition (0 first).
float rank(ivec2 idx) {
    vec2 c   = (vec2(idx) + 0.5) / m.sizes.zw;
    vec2 asp = vec2(aspect(), 1.0);
    int  style = int(m.reveal.y);
    if (style == STYLE_MELT)   return clamp((fbm(c * asp * 2.2 + m.push.z * 31.0) - 0.2) / 0.6, 0.0, 1.0);
    if (style == STYLE_PULL)   return clamp(length((c - m.extra.zw) * asp) / (0.75 * length(asp)), 0.0, 1.0);
    if (style == STYLE_WIPE) {
        vec2 d = m.reveal.zw;
        float lo = min(0.0, d.x) + min(0.0, d.y), hi = max(0.0, d.x) + max(0.0, d.y);
        return clamp((dot(c, d) - lo) / max(hi - lo, 1e-3) * 0.9 + 0.1 * hash12(vec2(idx) + 3.0), 0.0, 1.0);
    }
    return hash12(vec2(idx) * 1.37 + m.push.z * 97.0);
}

void main() {
    size = m.sizes.xy;
    B    = m.frame.x;
    ivec2 p     = ivec2(gl_FragCoord.xy);
    int   state = int(m.frame.y);
    if (m.extra.x > 0.5 || state == 0) {
        out_color = vec4(texelFetch(u_src, p, 0).rgb, 1.0);
        return;
    }

    ivec2 idx   = min(p / int(B), ivec2(m.sizes.zw) - 1);
    vec4  v     = texelFetch(u_vec, idx, 0);
    int   style = int(m.reveal.y);

    // A frame the encoder would have made a keyframe (most blocks intra, i.e. a cut in
    // the source) is dropped as well: the old picture just carries on.
    vec4  mean = textureLod(u_live, vec2(0.5), m.grid.z) * (m.grid.x * m.grid.y) / (m.sizes.z * m.sizes.w);
    bool  cut  = state == 1 && (m.cut.x > 0.5 || mean.a > 0.4 || mean.b > 0.06);

    vec2 mv = v.rg * m.mosh.x + field(idx);
    if (style == STYLE_GLITCH && m.reveal.x > 0.0 &&
        hash12(vec2(idx) + m.extra.y * 17.0) < 0.45) {
        mv = (vec2(hash12(vec2(idx) * 2.0 + m.extra.y), hash12(vec2(idx) * 3.0 - m.extra.y)) - 0.5)
           * B * 3.0;
    }
    mv = round(mv * 2.0) * 0.5;   // half-pel vectors
    vec3 ycc = to_ycc(textureLod(u_dec, (vec2(p) + 0.5 + mv) / size, 0.0).rgb);

    if (!cut) {
        // A held P-frame adds its residual again on every repeat, so it is turned down.
        float amount = m.mosh.y * (state == 2 ? 0.12 : 1.0);
        if (amount > 0.0) ycc += residual(p, v.rg) * amount;
        if (v.a > 0.5 && m.grid.w > 0.5) ycc = compressed(u_cur, p);
    }

    // Transition: macroblocks of the picture now arrive in the style's order, chroma
    // bleeding in a little ahead of luma.
    float pr = m.reveal.x;
    if (pr > 0.0) {
        float r = rank(idx);
        vec3  s = compressed(u_src, p);
        if (style != STYLE_BLOCKS && style != STYLE_GLITCH)
            ycc.yz = mix(ycc.yz, s.yz, smoothstep(r - 0.25, r, pr));
        if (pr > r) ycc = s;
    }
    out_color = vec4(clamp(to_rgb(ycc), 0.0, 1.0), 1.0);
}
