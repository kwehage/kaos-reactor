#version 450

layout(location = 0) in vec3 in_pos;
layout(location = 1) in vec2 in_uv;

layout(std140, binding = 0) uniform FrustumUBO {
    mat4 mvp;
    vec4 color;
} ubo;

layout(location = 0) out vec2 v_uv;

void main() {
    gl_Position = ubo.mvp * vec4(in_pos, 1.0);
    v_uv = in_uv;
}
