// Shared by the Gaussian splat passes. Mirrors GaussianSplats::PreprocessUbo.
layout(std140, binding = 0) uniform SplatUbo {
    mat4  model;     // object → world
    mat4  view;      // world → eye
    mat4  proj;      // eye → clip (with the backend's clip-space correction)
    vec4  cam_obj;   // xyz = camera position in object space
    vec4  viewport;  // x = width, y = height (pixels), z = near, w = far (sort key range)
    vec4  react0;    // x = scale multiplier, y = opacity multiplier, z = breathing, w = scatter
    vec4  react1;    // x = hue rotation (radians), y = brightness gain, z = extent, w = unused
    vec4  bands[8];  // 32 FFT bands in [0, 1], low to high
    uvec4 counts;    // x = Gaussians, y = SH words each, z = SH coefficients, w = groups per row
} u;

const uint kSplatGroup = 256u;
const uint kCulledKey  = 0xFFFFFFu;   // sorts last, drawn as nothing
