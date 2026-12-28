#version 450
#extension GL_GOOGLE_include_directive : require
layout(location = 0) in  vec2 frag_uv;
layout(location = 0) out vec4 out_color;
#include "pixel_sort_common.glsl"
#include "depth_frame.glsl"
layout(binding = 1) uniform sampler2D u_scene;
layout(binding = 2) uniform sampler2D u_bg;
layout(binding = 3) uniform sampler2D u_depth;

// The picture at the work resolution; alpha is its Model Depth, for the Depth key
// (0, near, without a map).
void main() {
    vec2 px = 0.5 / vec2(textureSize(u_scene, 0));
    vec2 at = clamp(s.rect.xy + frag_uv * s.rect.zw, s.rect.xy + px, s.rect.xy + s.rect.zw - px);
    vec4 c  = textureLod(u_scene, at, 0.0);
    float d = s.look.z > 0.5
        ? textureLod(u_depth, depth_frame_uv(frag_uv, s.depth_xf, s.depth_xf2, true), 0.0).r : 0.0;
    out_color = vec4(clamp(mix(textureLod(u_bg, at, 0.0).rgb, c.rgb, c.a), 0.0, 1.0), d);
}
