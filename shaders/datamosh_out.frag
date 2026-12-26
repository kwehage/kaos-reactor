#version 450
layout(location = 0) in  vec2 frag_uv;
layout(location = 0) out vec4 out_color;
layout(binding = 0) uniform sampler2D u_dec;

void main() {
    out_color = vec4(texture(u_dec, frag_uv).rgb, 1.0);
}
