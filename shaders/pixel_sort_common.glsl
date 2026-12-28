// Shared by the pixel sort passes (see kaos/reactor/pixel_sort.h).
layout(std140, binding = 0) uniform PixelSort {
    vec4 rect;    // the picture within the scene texture (uv)
    vec4 range;   // low, high (the key range that sorts), key (0 luma, 1 hue, 2 saturation, 3 depth), 1 = descending
    vec4 lines;   // line length (px), lines, 1 = vertical, longest span (px)
    vec4 look;    // amount, seed, 1 = a Model Depth map is present, _
    vec4 depth_xf;    // the depth map's framing (depth_frame.glsl)
    vec4 depth_xf2;
} s;
