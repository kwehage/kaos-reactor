// Shared by the slit-scan passes (see kaos/reactor/slit_scan.h).
layout(std140, binding = 0) uniform SlitScan {
    vec4 rect;    // the picture within the scene texture (uv)
    vec4 hist;    // newest slice, slices, delay (slices), amount
    vec4 shape;   // mode, 1 = reversed, aspect, time
    vec4 music;   // swell, pulse, wave count, 1 = y up (OpenGL)
    vec4 depth_xf;    // the depth map's framing (depth_frame.glsl)
    vec4 depth_xf2;
    vec4 depth_cfg;   // 1 = a Model Depth map is present, _, _, _
} s;
