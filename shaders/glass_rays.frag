#version 450
#extension GL_GOOGLE_include_directive : require
#include "glass_common.glsl"
layout(location = 0) in  vec2 frag_uv;
layout(location = 0) out vec4 out_color;   // rgb = light scattered to the eye, a = transmittance
layout(binding = 1) uniform sampler2D u_glass;    // mipped transmission
layout(binding = 2) uniform sampler3D u_den;
layout(binding = 3) uniform sampler3D u_shadow;

const int STEPS = 72;

float hg(float c, float k) {   // Henyey-Greenstein, normalised to average 1
    return (1.0 - k * k) / pow(1.0 + k * k - 2.0 * k * c, 1.5);
}

void main() {
    vec2 uv = (frag_uv - g.rect.xy) / g.rect.zw;
    if (any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0)))) {
        out_color = vec4(0.0, 0.0, 0.0, 1.0);
        return;
    }
    vec3  P    = vec3(glass_xy(uv), 0.0);
    vec3  view = vec3(0.0, 0.0, g.view.x) - P;      // glass -> camera
    float len  = length(view);
    vec3  vdir = view / len;
    float zmax = g.dom_size.z;
    float dz   = zmax / float(STEPS);
    float ds   = dz * len / g.view.x;

    float jit  = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
    vec3  sum  = vec3(0.0);
    float tr   = 1.0;
    // Front to back: from the near side of the smoke toward the glass.
    for (int i = 0; i < STEPS; i++) {
        float z   = zmax - (float(i) + jit) * dz;
        vec3  p   = P + view * (z / g.view.x);
        vec3  uvw = (p - g.dom_min.xyz) / g.dom_size.xyz;
        float fade  = 1.0 - smoothstep(0.75, 1.0, uvw.z);
        float sigma = (textureLod(u_den, uvw, 0.0).r * g.smoke_col.w + g.view.w) * fade;
        if (sigma < 1e-4) continue;

        vec2 hit; vec3 dir;
        float e  = lamp(p, hit, dir);
        vec2 huv = glass_uv(hit);
        vec2 edge = smoothstep(vec2(0.0), vec2(0.004), huv) * smoothstep(vec2(0.0), vec2(0.004), 1.0 - huv);
        float in_glass = edge.x * edge.y;

        // A lamp with some size blurs the pane's image with distance from it.
        float lod = log2(1.0 + g.misc.y * p.z * g.misc.z);
        vec3  T   = textureLod(u_glass, clamp(huv, 0.0, 1.0), lod).rgb * in_glass;
        float sh  = textureLod(u_shadow, uvw, 0.0).r;
        float c   = dot(dir, vdir);
        vec3  L   = g.light_col.rgb * e * T * sh * mix(hg(c, 0.55), hg(c, -0.2), 0.25);

        // Light bounced around inside the smoke: broad, soft and weakly shadowed.
        vec3  soft = textureLod(u_glass, clamp(huv, 0.0, 1.0), 5.0).rgb;
        L += g.light_col.rgb * soft * e * pow(sh, 0.2) * 0.5;
        L += vec3(g.misc.x);

        float a = 1.0 - exp(-sigma * ds);
        sum += tr * a * L * g.smoke_col.rgb;
        tr  *= 1.0 - a;
        if (tr < 0.005) break;
    }
    out_color = vec4(sum * exposure(u_glass), tr);
}
