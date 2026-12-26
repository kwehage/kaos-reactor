#version 450
#extension GL_GOOGLE_include_directive : require
layout(location = 0) in  vec2 frag_uv;
layout(location = 0) out vec4 out_color;
#include "pixel_sort_common.glsl"
layout(binding = 1) uniform sampler2D u_scene;
layout(binding = 2) uniform sampler2D u_bg;

// The picture at the work resolution.
void main() {
    vec2 px = 0.5 / vec2(textureSize(u_scene, 0));
    vec2 at = clamp(s.rect.xy + frag_uv * s.rect.zw, s.rect.xy + px, s.rect.xy + s.rect.zw - px);
    vec4 c  = textureLod(u_scene, at, 0.0);
    out_color = vec4(clamp(mix(textureLod(u_bg, at, 0.0).rgb, c.rgb, c.a), 0.0, 1.0), 1.0);
}
