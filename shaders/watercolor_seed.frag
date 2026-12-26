#version 450
#extension GL_GOOGLE_include_directive : require
layout(location = 0) in  vec2 frag_uv;
layout(location = 0) out vec4 out_color;   // rgb = pigment, a = stream function of the currents
#include "watercolor_common.glsl"
layout(binding = 1) uniform sampler2D u_scene;
layout(binding = 2) uniform sampler2D u_bg;

vec3 source(vec2 uv) {
    vec2 px = 0.5 / vec2(textureSize(u_scene, 0));
    vec2 at = clamp(w.rect.xy + uv * w.rect.zw, w.rect.xy + px, w.rect.xy + w.rect.zw - px);
    vec4 c  = textureLod(u_scene, at, 0.0);
    return mix(textureLod(u_bg, at, 0.0).rgb, c.rgb, c.a);
}

// Kuwahara filter over eight overlapping sectors: flattens the picture into washes the
// size of the brush while keeping the outlines between them.
void main() {
    const int RINGS = 5;
    vec2 unit = vec2(w.paint.w / w.frame.x, w.paint.w);
    vec3 mean[8];
    vec4 acc[8];
    vec3 centre = source(frag_uv);
    for (int k = 0; k < 8; k++) { mean[k] = centre; acc[k] = vec4(centre * centre, 1.0); }

    for (int r = 1; r <= RINGS; r++) {
        for (int i = 0; i < 16; i++) {
            float a = (float(i) + 0.5 * float(r & 1)) * 0.39269908;
            vec3  c = source(frag_uv + vec2(cos(a), sin(a)) * unit * float(r) / float(RINGS));
            int   k = i / 2;
            int   n = (k + ((i & 1) == 0 ? 7 : 1)) % 8;
            mean[k] += c;       acc[k] += vec4(c * c, 1.0);
            mean[n] += c * 0.5; acc[n] += vec4(c * c, 1.0) * 0.5;
        }
    }
    vec3  sum = vec3(0.0);
    float tot = 0.0;
    for (int k = 0; k < 8; k++) {
        vec3  m = mean[k] / acc[k].w;
        vec3  v = max(acc[k].rgb / acc[k].w - m * m, 0.0);
        float g = 1.0 / (1.0 + pow(dot(v, vec3(1.0)) * 900.0, 4.0));
        sum += m * (g + 1e-6);
        tot += g + 1e-6;
    }
    vec3 c = sum / tot;

    // Paint only darkens paper, so highlights are left bare and colour is what the
    // paper has to absorb.
    float l = dot(c, vec3(0.299, 0.587, 0.114));
    c = clamp(mix(vec3(l), c, 1.35), 0.0, 1.0);
    c = pow(c, vec3(0.72));   // thin paint never gets as dark as the picture
    c = mix(c, vec3(1.0), 0.05 + 0.12 * smoothstep(0.55, 0.95, l));

    vec2  q = frag_uv * vec2(w.frame.x, 1.0);
    float t = w.frame.z;
    float stream = noise(q * 3.0 + vec2(t * 0.22, 3.0)) + 0.35 * noise(q * 7.0 - vec2(0.0, t * 0.35))
                 + 0.10 * noise(q * 17.0 + vec2(9.0, t * 0.5));
    out_color = vec4(-log(max(c, vec3(0.03))), stream);
}
