// Shared by the stained-glass passes; mirrors StainedGlass::Ubo (std140).
//
// World space, in viewport heights: the glass is the plane z = 0 spanning
// x in [-ar/2, ar/2], y in [-0.5, 0.5] (y up). The lamp is at z < 0, the smoke and
// the camera at z > 0. The camera's frustum passes exactly through the glass edge.
layout(std140, binding = 0) uniform GlassUbo {
    vec4 dom_min;     // xyz = smoke domain corner, w = velocity cell size
    vec4 dom_size;    // xyz = smoke domain size
    vec4 step_;       // x = dt, y = time, z = 1 clears the simulation
    vec4 phys;        // x = buoyancy, y = vorticity, z = turbulence, w = wind speed
    vec4 emit;        // x = smoke/s, y = dissipation/s, z = cooling/s, w = pulse burst
    vec4 light_pos;   // xyz, w = 0 directional / 1 spot
    vec4 light_dir;   // xyz = unit aim, w = cos(outer cone)
    vec4 light_col;   // rgb = colour * brightness, w = cos(inner cone)
    vec4 smoke_col;   // rgb, w = extinction at smoke density 1
    vec4 glass;       // x = threshold, y = softness, z = saturation, w = backlight mix
    vec4 view;        // x = camera z, y = aspect, z = y_up, w = haze extinction
    vec4 rect;        // glass region of the frame: xy = uv offset, zw = uv scale
    vec4 misc;        // x = smoke ambient, y = lamp radius, z = glass texture height, w = frame
} g;

float luma(vec3 c) { return dot(c, vec3(0.2126, 0.7152, 0.0722)); }

vec2 glass_uv(vec2 xy) {
    float v = xy.y + 0.5;
    return vec2(xy.x / g.view.y + 0.5, g.view.z > 0.5 ? v : 1.0 - v);
}
vec2 glass_xy(vec2 uv) {
    return vec2((uv.x - 0.5) * g.view.y, g.view.z > 0.5 ? uv.y - 0.5 : 0.5 - uv.y);
}

// How the pane filters light: dark areas are opaque leading, light areas pass
// their own (optionally deepened) colour.
vec3 glass_transmission(vec3 c) {
    float l    = luma(c);
    float gate = smoothstep(g.glass.x - g.glass.y, g.glass.x + g.glass.y, l);
    return max(mix(vec3(l), c, g.glass.z), 0.0) * gate;
}

// Bright pictures pass far more light than leaded glass; expose for the average
// (top mip of the transmission texture) so neither washes out nor goes dark.
float exposure(sampler2D glass_mips) {
    return clamp(0.27 / (0.08 + luma(textureLod(glass_mips, vec2(0.5), 16.0).rgb)), 0.3, 1.3);
}

// Unshadowed light reaching p. `hit` is where the ray crossed the glass plane,
// `dir` its direction of travel; returns 0 where the lamp doesn't reach.
float lamp(vec3 p, out vec2 hit, out vec3 dir) {
    if (g.light_pos.w < 0.5) {
        dir = g.light_dir.xyz;
        hit = p.xy - dir.xy * (p.z / dir.z);
        return 1.0;
    }
    vec3  v  = p - g.light_pos.xyz;
    float d2 = dot(v, v);
    dir = v / sqrt(d2);
    hit = g.light_pos.xy + v.xy * (-g.light_pos.z / v.z);
    // Inverse square, normalised so the glass keeps its brightness as the lamp
    // is moved nearer or farther.
    float ref  = 0.35 - g.light_pos.z;
    float cone = smoothstep(g.light_dir.w, g.light_col.w, dot(dir, g.light_dir.xyz));
    return cone * ref * ref / d2;
}
