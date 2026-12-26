#version 450

layout(std140, binding = 0) uniform FrustumUBO {
    mat4 mvp;
    vec4 color;
} ubo;

layout(location = 0) out vec4 out_color;

void main() {
    out_color = ubo.color;
}
