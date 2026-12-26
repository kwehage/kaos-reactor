#version 450
layout(location = 0) in vec4 v_color;
layout(location = 1) in vec2 v_uv;
layout(location = 0) out vec4 frag_color;

void main() {
    float a = min(0.99, v_color.a * exp(-0.5 * dot(v_uv, v_uv)));
    if (a < 1.0 / 255.0) discard;
    frag_color = vec4(v_color.rgb, a);
}
