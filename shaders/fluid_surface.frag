#version 450

layout(location = 0) in  vec2 frag_uv;
layout(location = 0) out vec4 out_color;

layout(std140, binding = 0) uniform FluidSurfaceUBO {
    mat4 inv_proj;
    mat4 inv_view;  // eye→world, for dye interpolation from world X position
    vec4 color_a;
    vec4 color_b;
    vec4 params;   // x=refract_strength, y=unused, z=F0, w=H (tank half-size)
} fs;

layout(binding = 1) uniform sampler2D u_smooth_depth;  // bilaterally-blurred eye-space Z (.r)
layout(binding = 2) uniform sampler2D u_background;    // scene before fluid

// Reconstruct eye-space position from UV and stored eye-space Z.
vec3 eye_pos_from_depth(vec2 uv, float eye_z) {
    vec4 ndc = vec4(uv * 2.0 - 1.0, 0.0, 1.0);
    vec4 eh  = fs.inv_proj * ndc;
    vec3 dir = normalize(eh.xyz / eh.w);
    return dir * (eye_z / dir.z);
}

void main() {
    float depth = texture(u_smooth_depth, frag_uv).r;
    vec3  bg    = texture(u_background,   frag_uv).rgb;

    if (depth >= 0.0) {
        out_color = vec4(bg, 1.0);
        return;
    }

    // Reconstruct surface normal from depth gradient.
    vec2  ts  = 1.0 / vec2(textureSize(u_smooth_depth, 0));
    float dR  = texture(u_smooth_depth, frag_uv + vec2(ts.x, 0.0)).r;
    float dU  = texture(u_smooth_depth, frag_uv + vec2(0.0,  ts.y)).r;

    // Reconstruct eye-space position once (reused for normals and dye color).
    vec3 pC_eye = eye_pos_from_depth(frag_uv, depth);

    vec3 N = vec3(0.0, 0.0, 1.0);  // fallback: flat surface facing camera
    if (dR < 0.0 && dU < 0.0) {
        vec3 pR = eye_pos_from_depth(frag_uv + vec2(ts.x, 0.0), dR);
        vec3 pU = eye_pos_from_depth(frag_uv + vec2(0.0,  ts.y), dU);
        vec3 n  = normalize(cross(pR - pC_eye, pU - pC_eye));
        N = (n.z > 0.0) ? n : -n;  // ensure toward camera
    }

    // Dye colour: interpolate between color_a and color_b based on world-space X.
    // The fluid spawns color_a for X < 0 and color_b for X >= 0; as the PBF
    // solver mixes them, the colour tracks the actual particle positions.
    vec4 pC_world = fs.inv_view * vec4(pC_eye, 1.0);
    float tank_H  = fs.params.w;  // tank half-size (1.5 units)
    float mix_t   = clamp(pC_world.x / tank_H * 0.5 + 0.5, 0.0, 1.0);
    vec3 dye_color = mix(fs.color_a.rgb, fs.color_b.rgb, mix_t);

    // Refracted background: offset UV by surface normal XY.
    vec2 refract_uv = clamp(frag_uv + N.xy * fs.params.x, vec2(0.0), vec2(1.0));
    vec3 refracted  = texture(u_background, refract_uv).rgb;

    // Fresnel (Schlick): controls edge glow / specular mixing.
    float NdotV  = clamp(dot(N, vec3(0.0, 0.0, 1.0)), 0.0, 1.0);
    float F0     = fs.params.z;
    float fresnel = F0 + (1.0 - F0) * pow(1.0 - NdotV, 5.0);

    // Blinn-Phong specular from a fixed key light in eye space.
    vec3  L       = normalize(vec3(0.4, 0.8, 0.5));
    vec3  half_v  = normalize(vec3(0.0, 0.0, 1.0) + L);
    float spec    = pow(max(0.0, dot(N, half_v)), 80.0);
    float diffuse = max(0.0, dot(N, L));

    // Dye-emission body: always visible, modulated by diffuse lighting.
    // Blend a small amount of refracted background for surface detail.
    vec3 lit_dye    = dye_color * (0.35 + diffuse * 0.65);
    vec3 fluid_body = lit_dye * 0.75 + refracted * 0.25;

    // Add specular highlight (brighter at edges via fresnel).
    vec3 fluid_color = fluid_body + vec3(spec * (0.5 + fresnel * 0.5));

    out_color = vec4(clamp(fluid_color, 0.0, 1.0), 1.0);
}
