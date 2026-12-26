#version 450

struct Particle { vec4 pos_lt; vec4 vel_mlt; vec4 color; vec4 size_aux; };
layout(std430, binding = 0) readonly buffer Particles { Particle particles[]; };
layout(std140, binding = 1) uniform ParticleRenderUBO {
    mat4  view;
    mat4  proj;
    float stretch;
    float _pad0, _pad1, _pad2;
} cam;

layout(location = 0) out vec4 v_color;
layout(location = 1) out vec2 v_uv;

const vec2 QUAD[6] = vec2[](
    vec2(-1.0, -1.0), vec2( 1.0, -1.0), vec2( 1.0,  1.0),
    vec2(-1.0, -1.0), vec2( 1.0,  1.0), vec2(-1.0,  1.0)
);

void main() {
    Particle p = particles[gl_InstanceIndex];
    vec2     q = QUAD[gl_VertexIndex];
    v_uv = q;
    if (p.pos_lt.w <= 0.0) {
        gl_Position = vec4(0.0);
        v_color     = vec4(0.0);
        return;
    }
    float left = p.pos_lt.w / max(p.vel_mlt.w, 0.001);
    float age  = p.vel_mlt.w - p.pos_lt.w;
    float fade = smoothstep(0.0, 0.4, left);          // keeps its history, then thins out
    float glow = 1.0 + 1.2 * exp(-age * 3.0);         // growing tips are brightest

    vec4  at   = cam.view * vec4(p.pos_lt.xyz, 1.0);
    vec2  vel  = (cam.view * vec4(p.vel_mlt.xyz, 0.0)).xy;
    float v    = length(vel);
    vec2  fwd  = v > 1e-4 ? vel / v : vec2(0.0, 1.0);
    float size = p.size_aux.x;
    float len  = size + min(v * cam.stretch * 0.02, size * 12.0);
    at.xy += vec2(-fwd.y, fwd.x) * q.x * size + fwd * q.y * len;

    gl_Position = cam.proj * at;
    v_color     = vec4(p.color.rgb * glow, p.color.a * fade * sqrt(size / len));
}
