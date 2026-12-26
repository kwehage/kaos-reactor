#version 450
#extension GL_GOOGLE_include_directive : require
layout(location = 0) in  vec2 frag_uv;
layout(location = 0) out vec4 out_color;
#include "pixel_sort_common.glsl"
layout(binding = 1) uniform sampler2D u_src;
layout(binding = 2) uniform sampler2D u_sorted;

void main() {
    vec3 a = texture(u_src, frag_uv).rgb;
    vec3 b = texture(u_sorted, frag_uv).rgb;
    out_color = vec4(mix(a, b, clamp(s.look.x, 0.0, 1.0)), 1.0);
}
