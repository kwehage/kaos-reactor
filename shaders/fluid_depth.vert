#version 450

struct Particle { vec4 pos_lt; vec4 vel_mlt; vec4 color; vec4 size_aux; };
layout(std430, binding = 0) readonly buffer Particles { Particle particles[]; };
layout(std140, binding = 1) uniform ParticleRenderUBO {
    mat4  view;
    mat4  proj;
    float stretch;
    float _p0, _p1, _p2;
} cam;

layout(location = 0) out vec4  v_color;
layout(location = 1) out vec3  v_center_eye;  // sphere centre in eye space
layout(location = 2) out float v_radius;
layout(location = 3) out vec3  v_eye_pos;     // billboard vertex in eye space

const vec2 QUAD[6] = vec2[](
    vec2(-1.0,-1.0), vec2(1.0,-1.0), vec2(1.0, 1.0),
    vec2(-1.0,-1.0), vec2(1.0, 1.0), vec2(-1.0, 1.0)
);

void main() {
    Particle p = particles[gl_InstanceIndex];
    if (p.pos_lt.w <= 0.0) {
        gl_Position  = vec4(0.0);
        v_color      = vec4(0.0);
        v_center_eye = vec3(0.0);
        v_radius     = 0.0;
        v_eye_pos    = vec3(0.0);
        return;
    }

    // Use 2× the physical radius so adjacent imposters overlap on screen —
    // this ensures every gap pixel is covered by at least one billboard quad.
    float r   = p.size_aux.x * 2.0;
    vec3  ce  = (cam.view * vec4(p.pos_lt.xyz, 1.0)).xyz;
    vec2  off = QUAD[gl_VertexIndex] * r * 1.42;
    vec3  ep  = ce + vec3(off, 0.0);

    gl_Position  = cam.proj * vec4(ep, 1.0);
    v_color      = p.color;
    v_center_eye = ce;
    v_radius     = r;
    v_eye_pos    = ep;
}
