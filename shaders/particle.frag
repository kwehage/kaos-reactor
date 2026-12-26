#version 450

layout(location = 0) in vec4  v_color;
layout(location = 1) in vec2  v_uv;
layout(location = 2) in float v_stretch;  // 1.0 = circular disc, <1 = velocity streak

layout(location = 0) out vec4 out_color;

void main() {
    vec2  uv = v_uv * 2.0 - 1.0;
    float alpha;

    if (v_stretch > 0.95) {
        // Circular soft disc.
        float r2 = dot(uv, uv);
        if (r2 > 1.0) discard;
        alpha = 1.0 - sqrt(r2);
    } else {
        // Velocity streak: soft across width, fade at tips.
        if (abs(uv.x) > 1.0) discard;
        float x_fade = 1.0 - uv.x * uv.x;
        float y_fade = 1.0 - smoothstep(0.6, 1.0, abs(uv.y));
        alpha = x_fade * y_fade;
    }

    alpha     = alpha * alpha * v_color.a;
    out_color = vec4(v_color.rgb * alpha, alpha);
}
