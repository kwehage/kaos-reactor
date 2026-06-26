#version 450

layout(location = 0) in vec3 in_pos;
layout(location = 1) in vec3 in_normal;
layout(location = 2) in vec2 in_uv;

layout(location = 0) out vec3 frag_world_pos;
layout(location = 1) out vec3 frag_normal;
layout(location = 2) out vec2 frag_uv;

layout(std140, binding = 0) uniform Scene3DUBO {
    mat4 model;
    mat4 view;
    mat4 proj;
    vec4 camera_pos;
    vec4 light_dir;
    vec4 light_color;
    vec4 albedo;
    vec4 material;
    vec4 audio;
} ubo;

void main() {
    vec4 world  = ubo.model * vec4(in_pos, 1.0);
    frag_world_pos = world.xyz;
    frag_normal    = mat3(transpose(inverse(ubo.model))) * in_normal;
    frag_uv        = in_uv;
    gl_Position    = ubo.proj * ubo.view * world;
}
