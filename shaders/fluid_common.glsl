// Shared declarations for the PBF (Position Based Fluids) compute passes.
// NOTE: meson compiles each .comp standalone with no -I include path, so this
// block is pasted verbatim into every fluid_*.comp. Kept here as the canonical
// copy — edit this file, then mirror the change into each pass.

struct Particle { vec4 pos_lt; vec4 vel_mlt; vec4 color; vec4 size_aux; };
layout(std430, binding = 1) buffer Particles  { Particle particles[]; };
layout(std430, binding = 2) buffer Pred       { vec4 pred[];  };   // xyz=p*, w=lambda
layout(std430, binding = 3) buffer GridCount  { uint cell_count[]; };
layout(std430, binding = 4) buffer GridItems  { uint cell_items[]; };
layout(std430, binding = 5) buffer Delta      { vec4 delta[]; };   // xyz=Δp

layout(std140, binding = 0) uniform ParticleComputeUBO {
    vec4  emitter_pos;  // xyz = container centre
    vec4  emitter_dir;
    vec4  color_a;
    vec4  color_b;
    vec4  timing;
    vec4  speed;        // z=dt, w=elapsed
    vec4  audio;        // x=loudness, y=swell, z=pulse, w=shimmer
    vec4  field;        // x=gravity scale
    vec4  camera_pos;
    uvec4 ctrl;         // z=mode, w=max_particles
    vec4  fluid0;       // x=H half-extent, y=rest_density, z=viscosity, w=relax_eps
    vec4  fluid1;       // x=tilt_gain, y=impulse_gain, z=boundary_inset, w=stiffness
} cu;

const uint GRID   = 32u;
const uint NCELLS = GRID * GRID * GRID;
const uint MAXPER = 96u;

float cell_size() { return (2.0 * cu.fluid0.x) / float(GRID); }
ivec3 cell_coord(vec3 p) {
    vec3 lo = cu.emitter_pos.xyz - vec3(cu.fluid0.x);
    return clamp(ivec3(floor((p - lo) / cell_size())), ivec3(0), ivec3(int(GRID) - 1));
}
uint cell_index(ivec3 c) { return uint(c.x) + uint(c.y) * GRID + uint(c.z) * GRID * GRID; }

// Normalised kernels (peak = 1) so rest_density is O(neighbour count) and easy to tune.
float wpoly6(float r2, float h) {
    float h2 = h * h;
    if (r2 >= h2) return 0.0;
    float d = 1.0 - r2 / h2;
    return d * d * d;
}
vec3 wspiky_grad(vec3 rij, float r, float h) {
    if (r >= h || r <= 1e-6) return vec3(0.0);
    float d = 1.0 - r / h;
    return (-3.0 / h) * d * d * (rij / r);
}
