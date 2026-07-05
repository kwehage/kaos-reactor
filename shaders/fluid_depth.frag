#version 450

layout(std140, binding = 1) uniform ParticleRenderUBO {
    mat4  view;
    mat4  proj;
    float stretch;
    float _p0, _p1, _p2;
} cam;

layout(location = 0) in  vec4  v_color;
layout(location = 1) in  vec3  v_center_eye;
layout(location = 2) in  float v_radius;
layout(location = 3) in  vec3  v_eye_pos;

// out vec4 — R32F attachment only uses .r; vec4 avoids scalar-output driver bugs
layout(location = 0) out vec4 out_depth;

void main() {
    // Ray-sphere intersection in eye space.
    // Ray: P(t) = t * ray_dir, t > 0 (from eye origin).
    vec3  ray  = normalize(v_eye_pos);
    vec3  C    = v_center_eye;
    float b    = dot(ray, C);
    float disc = b * b - dot(C, C) + v_radius * v_radius;
    if (disc < 0.0) discard;

    // Front intersection (smaller t = closer to camera).
    float t = b - sqrt(disc);
    if (t <= 0.0) discard;

    vec3 hit = t * ray;

    // Write sphere CENTRE eye-Z (flat disc) rather than the curved hit-point depth.
    // Adjacent disc centres have nearly identical depths → the bilateral blur produces
    // a smooth surface instead of fighting per-sphere dome bumps.
    // gl_FragDepth still uses the actual surface hit so depth-testing between
    // overlapping instances remains correct.
    out_depth = vec4(v_center_eye.z, 0.0, 0.0, 0.0);

    // Reproject to depth buffer so sphere imposters occlude each other correctly.
    vec4 clip    = cam.proj * vec4(hit, 1.0);
    gl_FragDepth = clip.z / clip.w;
}
