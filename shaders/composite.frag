#version 450
layout(location = 0) in  vec2 frag_uv;
layout(location = 0) out vec4 out_color;
layout(binding = 0) uniform sampler2D u_scene;
layout(binding = 1) uniform sampler2D u_bg;
void main() {
    vec4 scene = texture(u_scene, frag_uv);
    vec4 bg    = texture(u_bg,    frag_uv);
    out_color  = mix(bg, scene, scene.a);
}
