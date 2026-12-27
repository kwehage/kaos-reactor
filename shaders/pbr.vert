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
    vec4 audio;         // x = Clouds input (kAudioScene), rest unused
    vec4 audio2;        // y = Roughness input (kAudioScene), rest unused
    vec4 light2_dir;
    vec4 light2_color;
    vec4 emissive;
    vec4 params;      // x=beat_pulse_amount, y=disp_scale, z=emissive_amount, w=roughness amount
    vec4 ambient;     // rgb=color, w=intensity
} ubo;

layout(std430, binding = 1) readonly buffer FftBins {
    float bins[];
};

void main() {
    // Map U coordinate to an FFT bin — low U = bass, high U = treble.
    int bin = clamp(int(in_uv.x * 512.0), 0, 511);
    float disp  = bins[bin] * ubo.params.y;
    vec3  pos   = in_pos + in_normal * disp;
    vec4  world = ubo.model * vec4(pos, 1.0);
    frag_world_pos = world.xyz;
    frag_normal    = mat3(transpose(inverse(ubo.model))) * in_normal;
    frag_uv        = in_uv;
    gl_Position    = ubo.proj * ubo.view * world;
}
