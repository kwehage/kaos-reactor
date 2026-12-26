#version 450
#extension GL_GOOGLE_include_directive : require
#include "glass_common.glsl"
layout(location = 0) in  vec2 frag_uv;
layout(location = 0) out vec4 out_color;
layout(binding = 1) uniform sampler2D u_scene;
layout(binding = 2) uniform sampler2D u_rays;   // half resolution, dithered
layout(binding = 3) uniform sampler2D u_glass;  // mipped transmission

void main() {
    vec3 scene = texture(u_scene, frag_uv).rgb;
    vec2 uv = (frag_uv - g.rect.xy) / g.rect.zw;
    if (any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0)))) {
        out_color = vec4(scene, 1.0);
        return;
    }

    // 4x4 tent over the ray buffer averages out its dither pattern.
    vec2 px = 1.0 / vec2(textureSize(u_rays, 0));
    vec4 rays = vec4(0.0);
    for (int y = 0; y < 4; y++)
        for (int x = 0; x < 4; x++)
            rays += texture(u_rays, frag_uv + (vec2(x, y) - 1.5) * px);
    rays /= 16.0;

    vec2 hit; vec3 dir;
    vec2 xy = glass_xy(uv);
    float e = lamp(vec3(xy, 0.0), hit, dir);
    vec3 lit   = glass_transmission(scene) * g.light_col.rgb * e * exposure(u_glass);
    vec3 panes = scene * 0.05 + lit;
    vec3 c = mix(scene, panes, g.glass.w) * rays.a + rays.rgb;

    // Roll highlights off by their strongest channel so colours stay saturated;
    // only extreme light bleaches toward white.
    float m = max(c.r, max(c.g, c.b));
    if (m > 0.6) {
        float r = 0.6 + 0.4 * (1.0 - exp(-(m - 0.6) / 0.55));
        c = mix(c * (r / m), vec3(r), 0.35 * (1.0 - exp(-max(m - 1.2, 0.0) * 0.6)));
    }

    float n = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
    out_color = vec4(c + (n - 0.5) / 255.0, 1.0);
}
