#version 450

layout(location = 0) in  vec2 frag_uv;
// out vec4 — R32F attachment only uses .r; vec4 avoids scalar-output driver bugs
layout(location = 0) out vec4 out_color;

// xy = texel step direction: (1/width, 0) for horizontal, (0, 1/height) for vertical.
layout(std140, binding = 0) uniform FluidBlurUBO { vec4 step; } blur;
layout(binding = 1) uniform sampler2D u_depth;

void main() {
    float center = texture(u_depth, frag_uv).r;
    if (center >= 0.0) { out_color = vec4(0.0); return; }  // no fluid — propagate sentinel

    vec2  dir     = blur.step.xy;
    float accum   = 0.0;
    float weight  = 0.0;
    // sigma_d set very high so the blur is effectively a pure Gaussian across all
    // fluid pixels.  Background pixels (depth>=0) are still skipped explicitly,
    // so the fluid/air edge is preserved even without bilateral depth weighting.
    float sigma_d = 5.0;

    for (int i = -12; i <= 12; ++i) {
        float d = texture(u_depth, frag_uv + dir * float(i)).r;
        if (d >= 0.0) continue;                              // skip empty pixels
        float ws = exp(-float(i * i) * 0.013889);           // spatial Gaussian (σ≈6 taps)
        float dd = d - center;
        float wd = exp(-(dd * dd) / (2.0 * sigma_d * sigma_d));
        float w  = ws * wd;
        accum  += d * w;
        weight += w;
    }
    float result = (weight > 0.0) ? accum / weight : center;
    out_color = vec4(result, 0.0, 0.0, 0.0);
}
