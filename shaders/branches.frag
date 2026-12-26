#version 450
layout(location = 0) in  vec4 v_color;
layout(location = 1) in  vec2 v_uv;
layout(location = 0) out vec4 out_color;

void main() {
    float r2 = dot(v_uv, v_uv);
    if (r2 > 1.0) discard;
    float a = (1.0 - r2) * (1.0 - r2) * v_color.a;
    // Covers less than it adds, so dense strands build up to white-hot.
    out_color = vec4(v_color.rgb * a, a * 0.35);
}
