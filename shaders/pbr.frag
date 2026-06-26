#version 450

layout(location = 0) in vec3 frag_world_pos;
layout(location = 1) in vec3 frag_normal;
layout(location = 2) in vec2 frag_uv;

layout(location = 0) out vec4 out_color;

layout(std140, binding = 0) uniform Scene3DUBO {
    mat4 model;
    mat4 view;
    mat4 proj;
    vec4 camera_pos;
    vec4 light_dir;
    vec4 light_color;  // w = intensity
    vec4 albedo;
    vec4 material;     // x=metallic, y=roughness
    vec4 audio;        // x=rms, y=bass, z=beat, w=onset
} ubo;

const float PI = 3.14159265358979;

float distribution_ggx(vec3 N, vec3 H, float roughness) {
    float a   = roughness * roughness;
    float a2  = a * a;
    float NdH = max(dot(N, H), 0.0);
    float d   = (NdH * NdH) * (a2 - 1.0) + 1.0;
    return a2 / (PI * d * d);
}

float geometry_schlick_ggx(float NdV, float roughness) {
    float r = roughness + 1.0;
    float k = (r * r) / 8.0;
    return NdV / (NdV * (1.0 - k) + k);
}

float geometry_smith(vec3 N, vec3 V, vec3 L, float roughness) {
    float NdV = max(dot(N, V), 0.0);
    float NdL = max(dot(N, L), 0.0);
    return geometry_schlick_ggx(NdV, roughness) *
           geometry_schlick_ggx(NdL, roughness);
}

vec3 fresnel_schlick(float cos_theta, vec3 F0) {
    return F0 + (1.0 - F0) * pow(clamp(1.0 - cos_theta, 0.0, 1.0), 5.0);
}

void main() {
    float audio_pulse = 1.0 + ubo.audio.x * 0.6 + ubo.audio.z * 0.4;
    vec3  albedo      = ubo.albedo.rgb * audio_pulse;
    float metallic    = ubo.material.x;
    float roughness   = clamp(ubo.material.y, 0.04, 1.0);

    vec3 N = normalize(frag_normal);
    vec3 V = normalize(ubo.camera_pos.xyz - frag_world_pos);
    vec3 L = normalize(-ubo.light_dir.xyz);
    vec3 H = normalize(V + L);

    vec3 F0 = mix(vec3(0.04), albedo, metallic);

    float NDF = distribution_ggx(N, H, roughness);
    float G   = geometry_smith(N, V, L, roughness);
    vec3  F   = fresnel_schlick(max(dot(H, V), 0.0), F0);

    vec3  kD        = (1.0 - F) * (1.0 - metallic);
    float NdL       = max(dot(N, L), 0.0);
    vec3  radiance  = ubo.light_color.rgb * ubo.light_color.w;

    float denom   = 4.0 * max(dot(N, V), 0.0) * NdL + 0.0001;
    vec3  specular = (NDF * G * F) / denom;

    vec3 Lo = (kD * albedo / PI + specular) * radiance * NdL;

    vec3 color = 0.03 * albedo + Lo;

    color = color / (color + vec3(1.0));
    color = pow(color, vec3(1.0 / 2.2));

    out_color = vec4(color, 1.0);
}
