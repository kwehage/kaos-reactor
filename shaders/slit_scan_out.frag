#version 450
#extension GL_GOOGLE_include_directive : require
// Time displacement: every part of the picture shows the past by a different amount,
// so motion bends and stretches across the frame. The past is a ring of frames.
layout(location = 0) in  vec2 frag_uv;
layout(location = 0) out vec4 out_color;
#include "slit_scan_common.glsl"
#include "depth_frame.glsl"
layout(binding = 1) uniform sampler2DArray u_hist;
layout(binding = 2) uniform sampler2D u_depth;

const int MODE_ROWS = 0, MODE_COLUMNS = 1, MODE_RADIAL = 2, MODE_LUMA = 3, MODE_WAVES = 4,
          MODE_DEPTH = 5;

vec3 at_delay(vec2 uv, float d) {
    float slices = s.hist.y;
    float d0 = floor(d), f = d - d0;
    float l0 = mod(s.hist.x - d0 + slices, slices);
    float l1 = mod(s.hist.x - d0 - 1.0 + slices, slices);
    return mix(texture(u_hist, vec3(uv, l0)).rgb, texture(u_hist, vec3(uv, l1)).rgb, f);
}

void main() {
    vec2  uv   = frag_uv;
    float y    = s.music.w > 0.5 ? 1.0 - uv.y : uv.y;   // from the top on every backend
    int   mode = int(s.shape.x + 0.5);
    float w;   // 0 = now, 1 = the full delay
    if (mode == MODE_COLUMNS)     w = uv.x;
    else if (mode == MODE_RADIAL) w = clamp(length((uv - 0.5) * vec2(s.shape.z, 1.0)) / 0.75, 0.0, 1.0);
    else if (mode == MODE_LUMA)   w = dot(texture(u_hist, vec3(uv, s.hist.x)).rgb, vec3(0.299, 0.587, 0.114));
    else if (mode == MODE_WAVES)  w = 0.5 + 0.5 * sin((y * s.music.z + s.shape.w * 0.6) * 6.2831853);
    else if (mode == MODE_DEPTH)  // far parts lag behind; nothing lags without a map
        w = s.depth_cfg.x > 0.5
            ? texture(u_depth, depth_frame_uv(uv, s.depth_xf, s.depth_xf2, true)).r : 0.0;
    else                          w = y;
    if (s.shape.y > 0.5) w = 1.0 - w;
    float d = clamp(w * s.hist.z, 0.0, s.hist.y - 1.001);
    vec3 now  = texture(u_hist, vec3(uv, s.hist.x)).rgb;
    out_color = vec4(mix(now, at_delay(uv, d), clamp(s.hist.w, 0.0, 1.0)), 1.0);
}
