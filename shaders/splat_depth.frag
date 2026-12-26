#version 450
// Writes depth where a Gaussian is mostly opaque, so particles drawn later hide behind it.
layout(location = 0) in vec4 v_color;
layout(location = 1) in vec2 v_uv;
layout(location = 0) out vec4 frag_color;

void main() {
    if (v_color.a * exp(-0.5 * dot(v_uv, v_uv)) < 0.5) discard;
    frag_color = vec4(0.0);
}
