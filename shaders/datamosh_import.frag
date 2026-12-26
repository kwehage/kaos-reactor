#version 450
#extension GL_GOOGLE_include_directive : require
layout(location = 0) in  vec2 frag_uv;
layout(location = 0) out vec4 out_color;   // rgb = picture, a = luma
#include "datamosh_common.glsl"
layout(binding = 1) uniform sampler2D u_scene;
layout(binding = 2) uniform sampler2D u_bg;

// The source frame the "encoder" sees, at the work resolution.
void main() {
    vec2 px = 0.5 / vec2(textureSize(u_scene, 0));
    vec2 at = clamp(m.rect.xy + frag_uv * m.rect.zw, m.rect.xy + px, m.rect.xy + m.rect.zw - px);
    vec4 c  = textureLod(u_scene, at, 0.0);
    vec3 rgb = clamp(mix(textureLod(u_bg, at, 0.0).rgb, c.rgb, c.a), 0.0, 1.0);
    out_color = vec4(rgb, dot(rgb, vec3(0.299, 0.587, 0.114)));
}
