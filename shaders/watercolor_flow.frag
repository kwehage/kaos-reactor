#version 450
#extension GL_GOOGLE_include_directive : require
layout(location = 0) in  vec2 frag_uv;
layout(location = 0) out vec4 out_color;   // rgb = pigment (absorbance), a = water
#include "watercolor_common.glsl"
layout(binding = 1) uniform sampler2D u_paint;
layout(binding = 2) uniform sampler2D u_seed;

void main() {
    vec2  asp = vec2(w.frame.x, 1.0);
    vec2  q   = frag_uv * asp;
    vec2  px  = 1.0 / w.sizes.xy;
    float dt  = w.frame.y;

    // Unpainted paper creeps back from ragged, blotchy edges.
    float blot  = 0.72 * fbm(q * 2.6 + 40.0) + 0.28 * fbm(q * 11.0 + 9.0);
    float cover = smoothstep(-0.035, 0.035, w.paint.z * 1.3 - 0.15 - blot);
    vec3  seed  = texture(u_seed, frag_uv).rgb * cover;
    if (w.frame.w > 0.5) { out_color = vec4(seed, 0.3); return; }

    vec2 e = 3.0 * px;
    vec2 curl = vec2(texture(u_seed, frag_uv + vec2(0, e.y)).a - texture(u_seed, frag_uv - vec2(0, e.y)).a,
                     texture(u_seed, frag_uv - vec2(e.x, 0)).a - texture(u_seed, frag_uv + vec2(e.x, 0)).a)
              * w.sizes.y / 6.0;

    vec4 here = texture(u_paint, frag_uv);
    vec4 l = texture(u_paint, frag_uv - vec2(px.x, 0)), r = texture(u_paint, frag_uv + vec2(px.x, 0));
    vec4 d = texture(u_paint, frag_uv - vec2(0, px.y)), u = texture(u_paint, frag_uv + vec2(0, px.y));

    float wet  = here.a;
    float flow = w.paint.x * (0.5 + 1.6 * w.look.w);
    vec2  vel  = curl * 0.017 * flow * (0.35 + wet);
    vel -= vec2(r.a - l.a, u.a - d.a) * w.sizes.y * 0.0009 * flow;   // water runs to dry paper

    // Clean water dropped on a damp wash shoves the pigment outwards into a crinkled rim.
    float splash = 0.0;
    vec4  ink    = vec4(0.0);
    for (int i = 0; i < 8; i++) {
        vec4 drop = w.drops[i];
        if (drop.w <= 0.0) continue;
        vec2  o = q - drop.xy;
        float a = length(o);
        if (a > drop.z * 1.4) continue;
        float R = drop.z * (0.30 + 0.95 * fbm(o * 6.0 + drop.xy * 31.0) + 0.35 * noise(o * 26.0 + drop.xy * 17.0));
        float inside = 1.0 - smoothstep(R * 0.75, R, a);
        vel   += o / max(a, 1e-4) * inside * smoothstep(0.0, R * 0.4, a) * drop.w * 0.16;
        splash = max(splash, inside * drop.w);
        if (w.inks[i].z > 0.5) {
            vec3  c = texture(u_seed, w.inks[i].xy).rgb;
            float g = dot(c, vec3(1.0 / 3.0));
            c = max(mix(vec3(g), c, 2.6), 0.0);   // the picture's own colour, but luminous
            c -= min(c.r, min(c.g, c.b)) * 0.85;
            float a_ink = (1.0 - smoothstep(R * 0.25, R, a)) * drop.w;
            if (a_ink > ink.a) ink = vec4(c, a_ink);
        }
    }

    vec4 p   = texture(u_paint, frag_uv - vel * dt / asp);
    vec4 avg = (l + r + d + u) * 0.25;
    p.rgb = mix(p.rgb, avg.rgb, clamp((0.10 + 0.5 * wet) * w.paint.x * dt * 30.0, 0.0, 0.8));
    p.a   = mix(p.a, avg.a, 0.5);

    // The seed picture is repainted patch by patch, not evenly, and not under fresh water.
    float patch_ = smoothstep(0.35, 0.65, fbm(q * 2.1 + vec2(w.frame.z * 0.23, -w.frame.z * 0.17)));
    float rate   = w.paint.y * (0.35 + 1.3 * patch_) * (1.0 - 0.85 * splash);
    p.rgb = mix(p.rgb, seed, 1.0 - exp(-rate * dt));
    p.rgb = mix(p.rgb, ink.rgb, 1.0 - exp(-ink.a * w.extra.x * dt * 7.0));
    p.a   = mix(p.a, 0.25 + 0.35 * patch_, 1.0 - exp(-1.2 * dt));
    p.a   = min(p.a + splash * dt * 6.0, 1.0);
    out_color = p;
}
