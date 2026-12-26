#version 450

struct Particle {
    vec4 pos_lt;    // xyz = world position, w = remaining lifetime
    vec4 vel_mlt;   // xyz = velocity, w = max_lifetime
    vec4 color;
    vec4 size_aux;  // x = display size
};

layout(std430, binding = 0) readonly buffer Particles {
    Particle particles[];
};

layout(std140, binding = 1) uniform ParticleRenderUBO {
    mat4  view;
    mat4  proj;
    float stretch;  // 0 = circular billboard, >0 = velocity-stretch multiplier
    float _pad0, _pad1, _pad2;
} cam;

layout(location = 0) out vec4  v_color;
layout(location = 1) out vec2  v_uv;
layout(location = 2) out float v_stretch;  // 1.0 = circular; <1 = wid/len aspect

// Two-triangle quad: local coords in [-1, 1].
const vec2 QUAD[6] = vec2[](
    vec2(-1.0, -1.0), vec2( 1.0, -1.0), vec2( 1.0,  1.0),
    vec2(-1.0, -1.0), vec2( 1.0,  1.0), vec2(-1.0,  1.0)
);

void main() {
    Particle p   = particles[gl_InstanceIndex];
    vec2     off = QUAD[gl_VertexIndex];

    if (p.pos_lt.w <= 0.0) {
        // Dead — collapse all 6 vertices to the same point (zero-area triangles).
        gl_Position = vec4(0.0);
        v_color     = vec4(0.0);
        v_uv        = vec2(0.0);
        v_stretch   = 1.0;
        return;
    }

    float life_frac = clamp(p.pos_lt.w / max(p.vel_mlt.w, 0.001), 0.0, 1.0);
    float size      = p.size_aux.x * life_frac;

    vec4 view_pos = cam.view * vec4(p.pos_lt.xyz, 1.0);

    if (cam.stretch > 0.001) {
        // Velocity-stretched billboard: align long axis with projected velocity.
        vec2  vel_xy = (cam.view * vec4(p.vel_mlt.xyz, 0.0)).xy;
        float speed  = length(vel_xy);
        if (speed > 0.0001) {
            vec2  fwd      = vel_xy / speed;
            vec2  rgt      = vec2(-fwd.y, fwd.x);
            float half_len = size * (1.0 + speed * cam.stretch);
            float half_wid = size * 0.5;
            view_pos.xy += rgt * (off.x * half_wid) + fwd * (off.y * half_len);
            v_stretch = half_wid / half_len;
        } else {
            view_pos.xy += off * size;
            v_stretch = 1.0;
        }
    } else {
        // Circular billboard.
        view_pos.xy += off * size;
        v_stretch = 1.0;
    }

    gl_Position = cam.proj * view_pos;
    v_color     = vec4(p.color.rgb, p.color.a * life_frac);
    v_uv        = off * 0.5 + 0.5;
}
