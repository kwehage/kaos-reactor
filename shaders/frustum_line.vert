#version 450

layout(location = 0) in vec3 in_pos;

layout(std140, binding = 0) uniform FrustumUBO {
    mat4 mvp;
    vec4 color;
} ubo;

void main() {
    gl_Position = ubo.mvp * vec4(in_pos, 1.0);
}
