#version 450
#extension GL_GOOGLE_include_directive : require
#include "glass_common.glsl"
layout(location = 0) in  vec2 frag_uv;
layout(location = 0) out vec4 out_color;
layout(binding = 1) uniform sampler2D u_scene;

void main() {
    out_color = vec4(glass_transmission(texture(u_scene, g.rect.xy + frag_uv * g.rect.zw).rgb), 1.0);
}
