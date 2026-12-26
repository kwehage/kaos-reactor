#version 450
#extension GL_GOOGLE_include_directive : require
layout(location = 0) in  vec2 frag_uv;
layout(location = 0) out vec4 out_color;
#include "watercolor_common.glsl"
layout(binding = 1) uniform sampler2D u_paint;

float grain(vec2 q) {   // cold-pressed paper: soft pits plus fibre
    return 0.75 * fbm(q * 70.0) + 0.25 * noise(q * 260.0);
}

vec3 pigment(vec2 uv) { return texture(u_paint, clamp(uv, 0.001, 0.999)).rgb; }

void main() {
    vec2  asp = vec2(w.frame.x, 1.0);
    vec2  q   = frag_uv * asp;
    float h   = grain(q);
    float e   = 0.0012;
    vec2  slope = vec2(grain(q + vec2(e, 0)) - h, grain(q + vec2(0, e)) - h);

    // The paper's texture breaks up the outlines of the washes.
    vec2 uv = frag_uv + ((vec2(noise(q * 60.0), noise(q * 60.0 + 31.0)) - 0.5) * 0.0035
                         + slope * 0.006) * w.look.y / asp;
    vec3 p  = pigment(uv);

    vec3 near = vec3(0.0), far = vec3(0.0);
    for (int i = 0; i < 8; i++) {
        float a = float(i) * 0.78539816 + 0.3;
        vec2  o = vec2(cos(a), sin(a)) / asp;
        near += pigment(uv + o * 0.004) / 8.0;
        far  += pigment(uv + o * 0.011) / 8.0;
    }
    // A drying wash carries pigment to its rim: the inside of an edge goes dark and the
    // paint just behind it pale.
    vec3 rim = max(p - near, 0.0) * 2.6 + max(p - far, 0.0) * 1.1 - max(far - p, 0.0) * 0.35;

    float wash  = 0.72 + 0.56 * fbm(q * 5.0 + 3.0);              // uneven dilution
    float pits  = 1.0 + (0.5 - h) * 0.9 * w.look.y;              // pigment settles in the pits
    vec3  d     = max(p + rim * w.look.x * 1.6, 0.0)
                * mix(1.0, wash, 0.25 + 0.6 * w.look.y) * max(pits, 0.1) * w.look.z;

    vec3  paper = mix(vec3(1.0), vec3(0.97, 0.944, 0.89), w.look.y) * (1.0 + (slope.x - slope.y) * 0.35 * w.look.y);
    out_color = vec4(clamp(paper * exp(-d), 0.0, 1.0), 1.0);
}
